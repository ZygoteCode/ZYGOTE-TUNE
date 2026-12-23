"""A song teaches itself: when a phrase comes back, the times it was sung before say which note comes next.

A pointer walks on the song already sung. At every stretch j it is either at 0 ("something new") or at an earlier
stretch i ("this is that note again"). From one stretch to the next it moves on with the phrase (1 - leave; now and then
by none or two, because a note may be cut in two or lost), or it leaves: to something new, or to any other place. This is a hidden Markov model and its filter is exact:

    A(j, i) = P(pointer = i | y before j) = (1 - leave) A'(j-1, i-1) + leave * again / (j-1)
    P(n | past) = A(j, 0) new(n) + sum over i of A(j, i) ((1 - vary) q(n; i) + vary new(n))
    q(n; j)  = p(y(j) | n) P(n | past) / Z                       what is finally believed of stretch j
    A'(j, i) = A(j, i) p(y(j), length(j) | pointer = i) / Z      p(y | i) = sum over n of ((1 - vary) q(n; i) + vary new(n)) p(y | n)

new(n) is a melody that moves by steps inside the key: P(n | the note before). q is what was believed the earlier times, so what is learned
travels from one time to the next and is counted once. It is attention with derived weights that reads its own past
outputs; nothing is trained here, and the network (intent.py) starts from it.
"""
from __future__ import annotations

import functools
import math

import torch

# How often a melody moves by 0, 1, 2 ... semitones, up and down together (vocal music: steps rule, leaps are rare).
STEP = [0.23, 0.13, 0.27, 0.11, 0.075, 0.07, 0.012, 0.045, 0.012, 0.015, 0.006, 0.002, 0.018]


@functools.lru_cache(maxsize=4)
def _steps(rows, device):
    n = torch.arange(rows, device=device)
    far = (n[:, None] - n[None]).abs()
    p = torch.tensor(STEP + [0.0015], device=device)[far.clamp(max=len(STEP))]
    return torch.where(far == 0, p, p / 2)                                        # from, to


def length_ratio(now, before):
    """p(length | the same note of the same phrase) / p(length | another note), for logarithms of lengths."""
    r = now - before
    near = math.exp(-0.98 - math.log(0.24)) / (1 + (r / 0.24) ** 2 / 4) ** 2.5
    return ((0.92 * near + 0.04) / (0.35 * near + 0.65 * torch.exp(-0.5 * (r / 0.9) ** 2 - math.log(0.9) - 0.92))).clamp(0.02, 20.0)


def recall(y, dur, own, prior, leave=0.2, again=0.35, vary=0.08, slip=0.06, memory=True, steps=True):
    """P(n | past) before every stretch (B, J, N), log q(n) after it (B, J, N) and P(pointer = 0) before it (B, J).
    own: B, J, N log p(y | n) on N absolute notes; prior: B, N P(n | key)."""
    B, J, N = own.shape
    device, length = y.device, torch.log(dur)
    own = torch.exp(own - own.max(2, keepdim=True).values)
    move = _steps(N, torch.device(device)) * prior[:, None]                       # B, from, to
    move = move / move.sum(2, keepdim=True).clamp(min=1e-12)
    q, before, free = torch.zeros(B, J, N, device=device), torch.zeros(B, J, N, device=device), torch.ones(B, J, device=device)
    zero, at = torch.ones(B, 1, device=device), torch.zeros(B, 0, device=device)   # P(pointer = 0), P(pointer = i) for i < j
    for j in range(J):
        new = prior if j == 0 or not steps else 0.15 * prior + 0.85 * torch.bmm(q[:, j - 1][:, None], move)[:, 0]
        p = new
        if j > 0 and memory:                                                     # the phrase goes on, or the pointer leaves
            on = torch.nn.functional.pad(at, (1, 0))                             # and now and then one more stretch, or one less
            on = (1 - 2 * slip) * on + slip * torch.nn.functional.pad(at, (0, 1)) + slip * torch.nn.functional.pad(at, (2, 0))[:, :-1]
            at = (1 - leave) * on + leave * again / j
            copy = at.sum(1, keepdim=True)
            zero = 1 - copy
            p = (zero + vary * copy) * new + (1 - vary) * torch.bmm(at[:, None], q[:, :j])[:, 0]
            free[:, j] = zero[:, 0]
        post = p * own[:, j]
        q[:, j] = post / post.sum(1, keepdim=True).clamp(min=1e-20)
        before[:, j] = p
        if j > 0 and memory:
            fresh = (new * own[:, j]).sum(1, keepdim=True)
            at = at * ((1 - vary) * torch.bmm(q[:, :j], own[:, j][..., None])[..., 0] + vary * fresh) * length_ratio(length[:, j:j + 1], length[:, :j])
            total = (at.sum(1, keepdim=True) + zero * fresh).clamp(min=1e-20)
            at = at / total
    return before, torch.log(q + 1e-9), free
