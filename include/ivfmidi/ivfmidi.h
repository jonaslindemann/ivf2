#pragma once

/**
 * @file ivfmidi.h
 * @brief All of ivfmidi: MIDI controllers mapped to properties, parameters, triggers and actions.
 *
 * - MidiDevices: input ports chosen by name, opened when plugged in, never blocking.
 * - ControlMap: bindings from controls to targets, smoothing, pickup, buttons, MIDI learn.
 * - Targets: properties of any ivf::PropertyInspectable, or named parameters.
 * - Bindings files: JSON, compatible with ivfmusic's controls files.
 */

#include <ivfmidi/bindings_file.h>
#include <ivfmidi/control.h>
#include <ivfmidi/control_map.h>
#include <ivfmidi/midi_devices.h>
#include <ivfmidi/targets.h>
