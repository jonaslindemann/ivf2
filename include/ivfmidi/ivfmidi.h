#pragma once

/**
 * @file ivfmidi.h
 * @brief All of ivfmidi: MIDI controllers mapped to properties, parameters, triggers and actions.
 *
 * - MidiDevices: input ports chosen by name, opened when plugged in, never blocking.
 * - ControlMap: bindings from controls to targets, smoothing, pickup, buttons, MIDI learn.
 * - Targets: properties of any ivf::PropertyInspectable, or named parameters.
 * - Bindings files: JSON, compatible with ivfmusic's controls files.
 * - Replays: recorded messages played back (tests, demos, bug reports).
 * - User interface (ivfui): MidiPanel, VirtualController, and ControlSurface, which sets
 *   everything up for a GLFWSceneWindow.
 */

#include <ivfmidi/bindings_file.h>
#include <ivfmidi/control.h>
#include <ivfmidi/control_map.h>
#include <ivfmidi/control_surface.h>
#include <ivfmidi/midi_devices.h>
#include <ivfmidi/midi_panel.h>
#include <ivfmidi/replay.h>
#include <ivfmidi/scene_window_midi.h>
#include <ivfmidi/snapshots.h>
#include <ivfmidi/targets.h>
#include <ivfmidi/virtual_controller.h>
