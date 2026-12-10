#include "TalkBoxProcessor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TalkBoxProcessor(); }
