#pragma once

#include "model/ProjectCommand.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace leeos::theme
{

inline const juce::Colour kBgWindow        {0xff121318};
inline const juce::Colour kBgPane          {0xff181a21};
inline const juce::Colour kBgHeader        {0xff1e212b};
inline const juce::Colour kBgControl       {0xff252936};

inline const juce::Colour kBorderUnfocused {0xff2b3040};
inline const juce::Colour kBorderFocused   {0xff5c8cff};

inline const juce::Colour kTextPrimary     {0xffe6e9f2};
inline const juce::Colour kTextMuted       {0xff8a92a6};

inline const juce::Colour kStepInactive    {0xff252936};
inline const juce::Colour kStepActive      {0xff5c8cff};
inline const juce::Colour kStepPlayhead    {0xff73daca};
inline const juce::Colour kCursorBorder    {0xfff7c566};
inline const juce::Colour kVisualFill      {0x40bb9af7};

inline const juce::Colour kModeNormal      {0xff5c8cff};
inline const juce::Colour kModeInsert      {0xff9ece6a};
inline const juce::Colour kModePlay        {0xff7dcfff};
inline const juce::Colour kModeVisual      {0xffbb9af7};
inline const juce::Colour kModeGrab        {0xffff9e64};
inline const juce::Colour kModeCommand     {0xffe0af68};
inline const juce::Colour kModePalette     {0xff73daca};

inline const juce::Colour kMeterLow        {0xff9ece6a};
inline const juce::Colour kMeterMid        {0xffe0af68};
inline const juce::Colour kMeterHigh       {0xfff7768e};

inline const juce::Colour kAccent          {0xff7aa2f7};
inline const juce::Colour kError           {0xfff7768e};

inline juce::Colour modeColour(InputMode mode) noexcept
{
    switch (mode)
    {
    case InputMode::Normal:       return kModeNormal;
    case InputMode::InsertStep:   return kModeInsert;
    case InputMode::PlayQwerty:   return kModePlay;
    case InputMode::Visual:       return kModeVisual;
    case InputMode::PlaylistGrab: return kModeGrab;
    case InputMode::CommandBar:   return kModeCommand;
    case InputMode::FuzzyPalette: return kModePalette;
    case InputMode::SamplePicker: return kModePalette;
    case InputMode::PathsManager: return kAccent;
    case InputMode::Help:         return kModePalette;
    case InputMode::ExitConfirm:  return kModeCommand;
    }
    return kModeNormal;
}

} // namespace leeos::theme
