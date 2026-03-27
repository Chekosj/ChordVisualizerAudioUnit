/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin editor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
SimpleEQAudioProcessorEditor::SimpleEQAudioProcessorEditor (SimpleEQAudioProcessor& p)
    : AudioProcessorEditor (&p),
      audioProcessor (p),
      midiKeyboard (keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    chordLabel.setJustificationType (juce::Justification::centred);
    chordLabel.setFont (juce::FontOptions (32.0f));
    chordLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    chordLabel.setText ("(no chord)", juce::dontSendNotification);
    addAndMakeVisible (chordLabel);

    genreBox.addItem ("Mariachi", 1);
    genreBox.addItem ("Pop", 2);
    genreBox.addItem ("Jazz", 3);
    genreBox.addItem ("Rock", 4);
    addAndMakeVisible (genreBox);
    genreAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (audioProcessor.apvts, "GENRE", genreBox);

    suggestionsLabel.setJustificationType (juce::Justification::centred);
    suggestionsLabel.setFont (juce::FontOptions (16.0f));
    suggestionsLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    suggestionsLabel.setText ("Next: -", juce::dontSendNotification);
    addAndMakeVisible (suggestionsLabel);

    addAndMakeVisible (midiKeyboard);
    keyboardState.addListener (this);

    setSize (500, 270);
    startTimerHz (30);
}

SimpleEQAudioProcessorEditor::~SimpleEQAudioProcessorEditor()
{
    keyboardState.removeListener (this);
    stopTimer();
}

//==============================================================================
void SimpleEQAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void SimpleEQAudioProcessorEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    chordLabel.setBounds (r.removeFromTop (50));
    genreBox.setBounds (r.removeFromTop (24).removeFromLeft (200));
    suggestionsLabel.setBounds (r.removeFromTop (24));
    midiKeyboard.setBounds (r);
}

void SimpleEQAudioProcessorEditor::timerCallback()
{
    chordLabel.setText (audioProcessor.getCurrentChordName(), juce::dontSendNotification);

    auto next = audioProcessor.getSuggestedNextChords();
    if (next.isEmpty())
        suggestionsLabel.setText ("Next: -", juce::dontSendNotification);
    else
        suggestionsLabel.setText ("Next: " + next.joinIntoString (", "), juce::dontSendNotification);
}

void SimpleEQAudioProcessorEditor::handleNoteOn (juce::MidiKeyboardState*, int, int midiNoteNumber, float)
{
    audioProcessor.injectMidiNoteOn (midiNoteNumber);
}

void SimpleEQAudioProcessorEditor::handleNoteOff (juce::MidiKeyboardState*, int, int midiNoteNumber, float)
{
    audioProcessor.injectMidiNoteOff (midiNoteNumber);
}
