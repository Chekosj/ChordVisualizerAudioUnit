/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <vector>
#include <algorithm>

//==============================================================================
SimpleEQAudioProcessor::SimpleEQAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       )
#endif
{
}

juce::AudioProcessorValueTreeState::ParameterLayout SimpleEQAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "GENRE", 1 },
        "Genre",
        juce::StringArray { "Mariachi", "Pop", "Jazz", "Rock" },
        1 /* default: Pop */));

    return { params.begin(), params.end() };
}

SimpleEQAudioProcessor::~SimpleEQAudioProcessor()
{
}

//==============================================================================
const juce::String SimpleEQAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool SimpleEQAudioProcessor::acceptsMidi() const
{
    return true;  // We use MIDI for chord display
}

bool SimpleEQAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool SimpleEQAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double SimpleEQAudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int SimpleEQAudioProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int SimpleEQAudioProcessor::getCurrentProgram()
{
    return 0;
}

void SimpleEQAudioProcessor::setCurrentProgram (int index)
{
}

const juce::String SimpleEQAudioProcessor::getProgramName (int index)
{
    return {};
}

void SimpleEQAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
}

//==============================================================================
void SimpleEQAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // Use this method as the place to do any pre-playback
    // initialisation that you need..
}

void SimpleEQAudioProcessor::releaseResources()
{
    // When playback stops, you can use this as an opportunity to free up any
    // spare memory, etc.
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool SimpleEQAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layouts);
    return true;
  #else
    // This is the place where you check if the layout is supported.
    // In this template code we only support mono or stereo.
    // Some plugin hosts, such as certain GarageBand versions, will only
    // load plugins that support stereo bus layouts.
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    // This checks if the input layout matches the output layout
   #if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
   #endif

    return true;
  #endif
}
#endif

void SimpleEQAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    // Update active notes from MIDI and chord display (thread-safe with injectMidiNoteOn/Off)
    {
        juce::ScopedLock lock (chordLock);
        for (const auto metadata : midiMessages)
        {
            const auto msg = metadata.getMessage();
            if (msg.isNoteOn(true))
                activeMidiNotes.insert(msg.getNoteNumber());
            else if (msg.isNoteOff())
                activeMidiNotes.erase(msg.getNoteNumber());
            else if (msg.isAllNotesOff())
                activeMidiNotes.clear();
        }
        updateChordFromActiveNotesUnlocked();
    }

    // In case we have more outputs than inputs, this code clears any output
    // channels that didn't contain input data, (because these aren't
    // guaranteed to be empty - they may contain garbage).
    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    for (int channel = 0; channel < totalNumInputChannels; ++channel)
    {
        auto* channelData = buffer.getWritePointer (channel);

        // ..do something to the data...
    }
}

//==============================================================================
bool SimpleEQAudioProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* SimpleEQAudioProcessor::createEditor()
{
    return new SimpleEQAudioProcessorEditor (*this);
}

//==============================================================================
juce::String SimpleEQAudioProcessor::getCurrentChordName() const
{
    juce::ScopedLock lock (chordLock);
    return currentChordName;
}

void SimpleEQAudioProcessor::injectMidiNoteOn (int noteNumber)
{
    juce::ScopedLock lock (chordLock);
    activeMidiNotes.insert(noteNumber);
    updateChordFromActiveNotesUnlocked();
}

void SimpleEQAudioProcessor::injectMidiNoteOff (int noteNumber)
{
    juce::ScopedLock lock (chordLock);
    activeMidiNotes.erase(noteNumber);
    updateChordFromActiveNotesUnlocked();
}

//==============================================================================
void SimpleEQAudioProcessor::updateChordFromActiveNotesUnlocked()
{
    if (activeMidiNotes.empty())
    {
        currentChordName = "(no chord)";
        suggestedNextChords.clear();
        return;
    }

    // Collect unique pitch classes (0–11) and find bass (lowest note)
    std::set<int> pitchClasses;
    int bassNote = 127;
    for (int note : activeMidiNotes)
    {
        pitchClasses.insert(note % 12);
        if (note < bassNote)
            bassNote = note;
    }
    int bassPc = bassNote % 12;

    static const char* noteNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

    // Try each pitch class as root so inversions (e.g. E-G-C) are recognized as the same chord (C)
    struct ChordMatch { int rootPc; juce::String chordType; };
    std::vector<ChordMatch> matches;

    auto intervalsFromRoot = [&pitchClasses](int rootPc) -> std::vector<int> {
        std::vector<int> iv;
        for (int pc : pitchClasses)
            iv.push_back((pc - rootPc + 12) % 12);
        std::sort(iv.begin(), iv.end());
        return iv;
    };

    auto addIfMatch = [&matches, &intervalsFromRoot](int rootPc, const std::vector<int>& target, const juce::String& chordType) {
        if (intervalsFromRoot(rootPc) == target)
            matches.push_back({ rootPc, chordType });
    };

    for (int candidateRoot : pitchClasses)
    {
        addIfMatch(candidateRoot, { 0, 3, 6, 9 }, "dim7");
        addIfMatch(candidateRoot, { 0, 3, 6, 10 }, "m7b5");
        addIfMatch(candidateRoot, { 0, 4, 7, 10 }, "7");
        addIfMatch(candidateRoot, { 0, 3, 7, 10 }, "m7");
        addIfMatch(candidateRoot, { 0, 4, 7, 11 }, "maj7");
        addIfMatch(candidateRoot, { 0, 3, 7, 11 }, "m(maj7)");
        addIfMatch(candidateRoot, { 0, 3, 6 }, "dim");
        addIfMatch(candidateRoot, { 0, 4, 8 }, "aug");
        addIfMatch(candidateRoot, { 0, 4, 7 }, "");   // major
        addIfMatch(candidateRoot, { 0, 3, 7 }, "m");   // minor
    }

    juce::String result;
    suggestedNextChords.clear();

    if (matches.empty())
        result = juce::String(noteNames[bassPc]) + "?";
    else
    {
        // Prefer root that is in the bass (shows correct inversion when root is in bass)
        const ChordMatch* chosen = &matches.front();
        for (const auto& m : matches)
            if (m.rootPc == bassPc) { chosen = &m; break; }
        juce::String rootName = noteNames[chosen->rootPc];
        result = chosen->chordType.isEmpty() ? rootName : rootName + chosen->chordType;

        const int genreIndex = (int) apvts.getRawParameterValue ("GENRE")->load();
        const auto add = [this] (juce::String s) { suggestedNextChords.addIfNotAlreadyThere (std::move (s)); };

        const bool isMajorish = (chosen->chordType == "" || chosen->chordType == "maj7" || chosen->chordType == "7");
        const bool isMinorish = (chosen->chordType == "m" || chosen->chordType == "m7");
        const bool isDominant = (chosen->chordType == "7");

        const auto maj = [] (int pc) { return juce::String (noteNames[(pc + 12) % 12]); };
        const auto min = [] (int pc) { return juce::String (noteNames[(pc + 12) % 12]) + "m"; };
        const auto dom7 = [] (int pc) { return juce::String (noteNames[(pc + 12) % 12]) + "7"; };

        // 0: Mariachi, 1: Pop, 2: Jazz, 3: Rock
        switch (genreIndex)
        {
            case 0: // Mariachi: strong I-IV-V motion + dominants
                if (isMajorish)
                {
                    add (maj (chosen->rootPc + 5));   // IV
                    add (maj (chosen->rootPc + 7));   // V
                    add (dom7 (chosen->rootPc + 7));  // V7
                    add (min (chosen->rootPc + 9));   // vi
                }
                else if (isMinorish)
                {
                    add (min (chosen->rootPc + 5));   // iv
                    add (dom7 (chosen->rootPc + 7));  // V7
                    add (maj (chosen->rootPc + 8));   // VI
                }
                break;

            case 2: // Jazz: ii–V–I and dominant resolutions (very simplified)
                if (isDominant)
                {
                    add (maj (chosen->rootPc + 5));    // V7 resolves down a 5th
                    add (min (chosen->rootPc + 0));    // keep as option: stay on root
                }
                else if (isMajorish)
                {
                    add (min (chosen->rootPc + 2));    // ii
                    add (dom7 (chosen->rootPc + 7));   // V7
                }
                else if (isMinorish)
                {
                    add (dom7 (chosen->rootPc + 7));   // V7
                    add (maj (chosen->rootPc + 3));    // bIII
                }
                break;

            case 3: // Rock: I–bVII–IV–V tendencies (kept simple/diatonic-ish)
                if (isMajorish)
                {
                    add (maj (chosen->rootPc + 5));    // IV
                    add (maj (chosen->rootPc + 7));    // V
                    add (maj (chosen->rootPc + 10));   // bVII
                }
                else if (isMinorish)
                {
                    add (maj (chosen->rootPc + 3));    // bIII
                    add (maj (chosen->rootPc + 5));    // IV
                    add (maj (chosen->rootPc + 10));   // bVII
                }
                break;

            case 1: // Pop (default): IV, V, vi for major; iv, V, VI for minor
            default:
                if (isMajorish)
                {
                    add (maj (chosen->rootPc + 5));    // IV
                    add (maj (chosen->rootPc + 7));    // V
                    add (min (chosen->rootPc + 9));    // vi
                }
                else if (isMinorish)
                {
                    add (min (chosen->rootPc + 5));    // iv
                    add (maj (chosen->rootPc + 7));    // V
                    add (maj (chosen->rootPc + 8));    // VI
                }
                break;
        }
    }
    currentChordName = result;
}

juce::StringArray SimpleEQAudioProcessor::getSuggestedNextChords() const
{
    juce::ScopedLock lock (chordLock);
    return suggestedNextChords;
}

//==============================================================================
void SimpleEQAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // You should use this method to store your parameters in the memory block.
    // You could do that either as raw data, or use the XML or ValueTree classes
    // as intermediaries to make it easy to save and load complex data.
}

void SimpleEQAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // You should use this method to restore your parameters from this memory block,
    // whose contents will have been created by the getStateInformation() call.
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SimpleEQAudioProcessor();
}
