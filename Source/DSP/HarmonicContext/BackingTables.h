#pragma once

namespace zygote::tune
{
// Written by ML/build_backing.py --learn, from songs of the training side only (ML/zt_ml/backing_fit.py).

/** What tells the key of an accompaniment, major and minor: how much every degree sounds, how much in the bass, major and minor triads on it. */
inline constexpr float kBackingKey[2][48] {
        { 3.9251f, -1.4608f, 0.3184f, -3.4204f, 1.5774f, 0.6125f, -1.4604f, 3.4199f, -1.1222f, 0.4952f, -3.7559f, 1.2242f,
          2.3817f, -0.0366f, 0.5463f, -1.8730f, -0.1514f, 0.5689f, -0.7936f, 2.2569f, -0.6719f, 0.4513f, -1.3357f, -0.9401f,
          5.1085f, -0.3683f, -1.7421f, -0.9529f, 0.0294f, -0.4732f, 0.2652f, 1.8984f, -1.0130f, -0.2014f, -0.6910f, -1.2475f,
          -0.2441f, -0.2386f, 1.2641f, 0.3176f, 0.8047f, -2.0164f, 0.0703f, -1.3301f, -0.3503f, 0.6801f, -0.4470f, -1.2349f },
        { 3.5452f, -1.9380f, 0.9428f, 1.6955f, -2.9772f, 0.3281f, -1.7016f, 3.3563f, 0.0495f, -2.5581f, -0.6767f, -0.4181f,
          2.8604f, -1.8310f, 0.1369f, 2.6755f, -1.5711f, -0.7564f, -0.9850f, 1.3149f, 0.6777f, -2.3654f, 0.4469f, -1.0060f,
          1.5273f, -1.0058f, -1.2204f, -0.4966f, -0.5418f, -0.3332f, -0.5535f, 1.8256f, -0.4194f, -0.2047f, 0.8398f, -0.0287f,
          4.0767f, 0.0762f, -0.4586f, -0.4762f, -0.6730f, 0.9261f, -0.2604f, 0.7387f, 0.0418f, -1.1664f, -0.4476f, 0.3468f }
};
/** How far that is to be believed after so many seconds. */
inline constexpr float kBackingSeconds[] { 2.0f, 4.0f, 8.0f, 16.0f, 30.0f, 40.0f }, kBackingGain[] { 0.5574f, 0.7181f, 0.9262f, 1.0466f, 1.2288f, 1.2652f };
/** How a sung note agrees with what sounds under it: by the interval from the note up to that (0 the same, 7 a fifth above it), and by its degree
    over the root of a major and of a minor triad. */
inline constexpr float kBackingAgrees[3][12] { { -0.3321f, -0.6065f, -0.6883f, 0.4622f, 0.5185f, 0.2018f, 0.2648f, 0.1743f, 0.5197f, 0.6833f, -0.2411f, -0.9566f },
        { 1.3227f, -0.3639f, -0.5717f, 0.0816f, 0.5642f, -0.2394f, -0.1410f, 0.9788f, -0.6507f, -0.5735f, 0.0858f, -0.4932f },
        { 0.2883f, -0.1673f, -0.1914f, -0.0997f, 0.8900f, -0.3259f, -0.0254f, -0.1621f, 0.5730f, -0.0130f, -0.3137f, -0.4528f } };
/** How much that counts for a long note, and in how many seconds it comes to it. */
inline constexpr double kBackingWorth = 1.804, kBackingSoon = 0.288;
} // namespace zygote::tune
