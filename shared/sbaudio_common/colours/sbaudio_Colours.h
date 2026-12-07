#pragma once

// Felles palett. Verdiene byttes ut av sbaudio::setTheme() i plugins med eget tema (se gui/sbaudio_Theme.h).
namespace sbaudio::colours
{
    inline juce::Colour bg        { 0xff0f1115 };
    inline juce::Colour panel     { 0xff181b21 };
    inline juce::Colour panelEdge { 0xff262a33 };
    inline juce::Colour well      { 0xff0b0d10 };
    inline juce::Colour text      { 0xffc9ced6 };
    inline juce::Colour textDim   { 0xff6d7480 };
    inline juce::Colour accent    { 0xff3fd0c9 }; // cyan
    inline juce::Colour amber     { 0xffffa53d };
    inline juce::Colour slate     { 0xff5a6b8c };
    inline juce::Colour red       { 0xffe0566b };
    inline juce::Colour violet    { 0xffa98bff };
    inline juce::Colour writeCol  { 0xffd94a4a };
    inline juce::Colour readCol   { 0xff3fbf6a };
}
