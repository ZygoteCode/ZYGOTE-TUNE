#include "Presets/PresetManager.h"

#include "Parameters/ParameterLayout.h"

#if __has_include(<ZygoteTuneFactoryPresets.h>)
 #include <ZygoteTuneFactoryPresets.h>
 #define ZYGOTE_HAS_FACTORY_PRESETS 1
#else
 #define ZYGOTE_HAS_FACTORY_PRESETS 0
#endif

namespace zygote::presets
{
namespace
{
    constexpr const char* kPresetNameProperty = "presetName";

    bool isUserFile (const juce::File& f) { return f.hasFileExtension ("json") && ! f.getFileName().startsWithChar ('.'); }

    juce::String sanitiseFileName (const juce::String& name)
    {
        return juce::File::createLegalFileName (name.trim()).replaceCharacter (' ', '_');
    }
} // namespace

PresetManager::PresetManager (juce::AudioProcessorValueTreeState& s) : state (s)
{
    loadFactoryPresets();
    loadFavourites();
    refresh();
}

namespace
{
    juce::File& rootOverride()
    {
        static juce::File folder;
        return folder;
    }
} // namespace

void PresetManager::setRootDirectoryOverride (const juce::File& folder)
{
    rootOverride() = folder;
}

juce::File PresetManager::getRootDirectory()
{
    if (rootOverride() != juce::File())
        return rootOverride();
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ZYGOTE TUNE");
}

juce::File PresetManager::getUserPresetDirectory()
{
    return getRootDirectory().getChildFile ("Presets").getChildFile ("User");
}

//==================================================================================================
juce::Result PresetManager::parse (const juce::String& text, PresetInfo& info, juce::var& parameters)
{
    juce::var root;
    const auto result = juce::JSON::parse (text, root);
    if (result.failed())
        return juce::Result::fail ("invalid JSON: " + result.getErrorMessage());
    if (! root.isObject())
        return juce::Result::fail ("the preset is not a JSON object");
    if (root["schema"].toString() != kSchemaName)
        return juce::Result::fail ("not a ZYGOTE TUNE preset");
    if ((int) root["schemaVersion"] > kSchemaVersion)
        return juce::Result::fail ("preset written by a newer version of ZYGOTE TUNE");
    if (root["name"].toString().trim().isEmpty())
        return juce::Result::fail ("the preset has no name");
    if (! root["parameters"].isObject())
        return juce::Result::fail ("the preset has no parameters object");

    info.name           = root["name"].toString().trim();
    info.category       = root["category"].toString().trim();
    info.description    = root["description"].toString();
    info.intendedSource = root["intendedSource"].toString();
    info.intendedResult = root["intendedResult"].toString();
    info.limitations    = root["limitations"].toString();
    if (info.category.isEmpty())
        info.category = "User";
    parameters = root["parameters"];
    return juce::Result::ok();
}

void PresetManager::loadFactoryPresets()
{
    factory.clear();
#if ZYGOTE_HAS_FACTORY_PRESETS
    for (int i = 0; i < ZygoteTuneFactoryPresets::namedResourceListSize; ++i)
    {
        int size = 0;
        const char* data = ZygoteTuneFactoryPresets::getNamedResource (ZygoteTuneFactoryPresets::namedResourceList[i], size);
        if (data == nullptr || size <= 0)
            continue;
        PresetInfo info;
        juce::var params;
        info.json = juce::String::fromUTF8 (data, size);
        if (parse (info.json, info, params).failed())
        {
            jassertfalse; // factory presets are validated by the test suite
            continue;
        }
        info.factory = true;
        info.key = "factory:" + info.name;
        factory.push_back (std::move (info));
    }
    std::stable_sort (factory.begin(), factory.end(), [] (const PresetInfo& a, const PresetInfo& b) {
        return a.category != b.category ? a.category < b.category : a.name < b.name;
    });
#endif
}

void PresetManager::refresh()
{
    presets = factory;
    const auto dir = getUserPresetDirectory();
    if (dir.isDirectory())
    {
        auto files = dir.findChildFiles (juce::File::findFiles, false, "*.json");
        files.sort();
        for (const auto& f : files)
        {
            if (! isUserFile (f))
                continue;
            PresetInfo info;
            juce::var params;
            if (parse (f.loadFileAsString(), info, params).failed())
                continue; // unreadable user files are skipped, never deleted
            info.factory = false;
            info.file = f;
            info.key = "user:" + f.getFileName();
            presets.push_back (std::move (info));
        }
    }
}

//==================================================================================================
juce::Result PresetManager::applyJson (const juce::String& text, const juce::String& displayName)
{
    PresetInfo info;
    juce::var params;
    const auto result = parse (text, info, params);
    if (result.failed())
        return result;

    // Every parameter is set: values missing from the file revert to defaults, so a preset
    // always produces the same sound regardless of the previous state.
    for (auto* p : state.processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged == nullptr || params::isExcludedFromPresets (ranged->getParameterID()))
            continue;
        const auto pid = ranged->getParameterID();
        float normalised = ranged->getDefaultValue();
        const auto value = params[juce::Identifier (pid)];
        if (! value.isVoid())
        {
            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (ranged); choice != nullptr && value.isString())
            {
                // Choices (mode, character) are stored by name, which is robust to reordering.
                const int index = choice->choices.indexOf (value.toString(), true);
                normalised = index >= 0 ? ranged->convertTo0to1 ((float) index) : ranged->getDefaultValue();
            }
            else if (value.isBool())
            {
                normalised = (bool) value ? 1.0f : 0.0f;
            }
            else
            {
                const auto range = ranged->getNormalisableRange();
                normalised = ranged->convertTo0to1 (juce::jlimit (range.start, range.end, (float) (double) value));
            }
        }
        ranged->beginChangeGesture();
        ranged->setValueNotifyingHost (normalised);
        ranged->endChangeGesture();
    }
    setCurrentName (displayName.isNotEmpty() ? displayName : info.name);
    return juce::Result::ok();
}

bool PresetManager::load (int index)
{
    if (index < 0 || index >= (int) presets.size())
        return false;
    const auto& p = presets[(size_t) index];
    const auto text = p.factory ? p.json : p.file.loadFileAsString();
    return applyJson (text, p.name).wasOk();
}

bool PresetManager::loadNext (int direction)
{
    if (presets.empty())
        return false;
    const int n = (int) presets.size();
    const int current = getCurrentIndex();
    const int next = current < 0 ? (direction > 0 ? 0 : n - 1) : ((current + direction) % n + n) % n;
    return load (next);
}

int PresetManager::getCurrentIndex() const
{
    const auto name = getCurrentName();
    for (size_t i = 0; i < presets.size(); ++i)
        if (presets[i].name == name)
            return (int) i;
    return -1;
}

juce::String PresetManager::getCurrentName() const
{
    return state.state.getProperty (kPresetNameProperty).toString();
}

void PresetManager::setCurrentName (const juce::String& name)
{
    state.state.setProperty (kPresetNameProperty, name, nullptr);
}

//==================================================================================================
juce::String PresetManager::captureCurrent (const juce::String& name, const juce::String& category,
                                            const juce::String& description) const
{
    auto* parameters = new juce::DynamicObject();
    for (auto* p : state.processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged == nullptr || params::isExcludedFromPresets (ranged->getParameterID()))
            continue;
        const auto pid = ranged->getParameterID();
        const float value = ranged->convertFrom0to1 (ranged->getValue());
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (ranged))
            parameters->setProperty (pid, choice->getCurrentChoiceName());
        else if (dynamic_cast<juce::AudioParameterBool*> (ranged) != nullptr)
            parameters->setProperty (pid, value >= 0.5f);
        else
            parameters->setProperty (pid, std::round ((double) value * 1000.0) / 1000.0);
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("schema", kSchemaName);
    root->setProperty ("schemaVersion", kSchemaVersion);
    root->setProperty ("name", name);
    root->setProperty ("category", category.isNotEmpty() ? category : juce::String ("User"));
    root->setProperty ("description", description);
    root->setProperty ("intendedSource", "");
    root->setProperty ("intendedResult", "");
    root->setProperty ("limitations", "");
    root->setProperty ("author", "User");
    root->setProperty ("version", "1.0.0");
    root->setProperty ("parameters", juce::var (parameters));
    return juce::JSON::toString (juce::var (root), false);
}

juce::Result PresetManager::saveUser (const juce::String& name, const juce::String& category, const juce::String& description)
{
    if (name.trim().isEmpty())
        return juce::Result::fail ("Please enter a preset name.");
    const auto dir = getUserPresetDirectory();
    if (! dir.isDirectory() && ! dir.createDirectory())
        return juce::Result::fail ("Cannot create " + dir.getFullPathName());
    const auto file = dir.getChildFile (sanitiseFileName (name) + ".json");
    if (! file.replaceWithText (captureCurrent (name.trim(), category, description)))
        return juce::Result::fail ("Cannot write " + file.getFullPathName());
    refresh();
    setCurrentName (name.trim());
    return juce::Result::ok();
}

juce::Result PresetManager::renameUser (int index, const juce::String& newName)
{
    if (index < 0 || index >= (int) presets.size() || presets[(size_t) index].factory)
        return juce::Result::fail ("Only user presets can be renamed.");
    if (newName.trim().isEmpty())
        return juce::Result::fail ("Please enter a preset name.");
    const auto& p = presets[(size_t) index];
    juce::var root;
    if (juce::JSON::parse (p.file.loadFileAsString(), root).failed() || ! root.isObject())
        return juce::Result::fail ("The preset file cannot be read.");
    root.getDynamicObject()->setProperty ("name", newName.trim());
    const auto target = p.file.getSiblingFile (sanitiseFileName (newName) + ".json");
    if (target != p.file && target.exists())
        return juce::Result::fail ("A preset with this name already exists.");
    if (! target.replaceWithText (juce::JSON::toString (root, false)))
        return juce::Result::fail ("Cannot write " + target.getFullPathName());
    if (target != p.file)
        p.file.deleteFile();
    const bool wasCurrent = getCurrentName() == p.name;
    const int favouriteIndex = favourites.indexOf (p.key);
    if (favouriteIndex >= 0)
    {
        favourites.set (favouriteIndex, "user:" + target.getFileName());
        saveFavourites();
    }
    refresh();
    if (wasCurrent)
        setCurrentName (newName.trim());
    return juce::Result::ok();
}

juce::Result PresetManager::duplicate (int index)
{
    if (index < 0 || index >= (int) presets.size())
        return juce::Result::fail ("No preset selected.");
    const auto& p = presets[(size_t) index];
    juce::var root;
    if (juce::JSON::parse (p.factory ? p.json : p.file.loadFileAsString(), root).failed() || ! root.isObject())
        return juce::Result::fail ("The preset cannot be read.");
    const auto dir = getUserPresetDirectory();
    if (! dir.isDirectory() && ! dir.createDirectory())
        return juce::Result::fail ("Cannot create " + dir.getFullPathName());
    juce::String name = p.name + " (copy)";
    for (int n = 2; dir.getChildFile (sanitiseFileName (name) + ".json").exists(); ++n)
        name = p.name + " (copy " + juce::String (n) + ")";
    root.getDynamicObject()->setProperty ("name", name);
    root.getDynamicObject()->setProperty ("author", "User");
    if (! dir.getChildFile (sanitiseFileName (name) + ".json").replaceWithText (juce::JSON::toString (root, false)))
        return juce::Result::fail ("Cannot write the copy.");
    refresh();
    return juce::Result::ok();
}

juce::Result PresetManager::deleteUser (int index)
{
    if (index < 0 || index >= (int) presets.size() || presets[(size_t) index].factory)
        return juce::Result::fail ("Factory presets cannot be deleted.");
    const auto p = presets[(size_t) index];
    // Moved to the recycle bin where the platform supports it, so a deletion can be undone.
    // (With a test folder override the file is removed directly, keeping the bin clean.)
    const bool useTrash = rootOverride() == juce::File();
    if (! (useTrash && p.file.moveToTrash()) && ! p.file.deleteFile())
        return juce::Result::fail ("Cannot delete " + p.file.getFullPathName());
    favourites.removeString (p.key);
    saveFavourites();
    refresh();
    return juce::Result::ok();
}

//==================================================================================================
void PresetManager::loadFavourites()
{
    favourites.clear();
    const auto f = getRootDirectory().getChildFile ("favorites.json");
    juce::var v;
    if (f.existsAsFile() && juce::JSON::parse (f.loadFileAsString(), v).wasOk() && v.isArray())
        for (const auto& item : *v.getArray())
            favourites.addIfNotAlreadyThere (item.toString());
}

void PresetManager::saveFavourites() const
{
    const auto root = getRootDirectory();
    if (! root.isDirectory() && ! root.createDirectory())
        return;
    juce::Array<juce::var> list;
    for (const auto& k : favourites)
        list.add (k);
    root.getChildFile ("favorites.json").replaceWithText (juce::JSON::toString (juce::var (list), false));
}

void PresetManager::toggleFavourite (int index)
{
    if (index < 0 || index >= (int) presets.size())
        return;
    const auto& key = presets[(size_t) index].key;
    if (favourites.contains (key))
        favourites.removeString (key);
    else
        favourites.add (key);
    saveFavourites();
}

bool PresetManager::isFavourite (int index) const
{
    return index >= 0 && index < (int) presets.size() && favourites.contains (presets[(size_t) index].key);
}

} // namespace zygote::presets
