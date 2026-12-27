#pragma once
#include "MasterRack.h"

class FilterlaborProcessor;
std::unique_ptr<juce::DocumentWindow> makeTrackWindow (FilterlaborProcessor&, MasterRack&, const juce::String&);
std::unique_ptr<juce::Component> makeMasterPanel (FilterlaborProcessor&);
std::unique_ptr<juce::DocumentWindow> makeMasterWindow (FilterlaborProcessor&);
