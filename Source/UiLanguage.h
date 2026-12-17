#pragma once
#include <juce_core/juce_core.h>

namespace ui
{
    enum class Language { english, german };

    Language language() noexcept;
    void loadLanguage();
    bool saveLanguage (Language);
    juce::String translate (const juce::String& source);
    inline juce::String translate (const char* utf8) { return ui::translate (juce::String::fromUTF8 (utf8)); }
}
