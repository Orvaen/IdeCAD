#pragma once

#include <string>

#include "model/scene.h"

// The model on disk, in IdeCAD's own format: a text file that lists every
// object with its solids, its nozzles and, for a pipe line, its data.
//
//   IDECAD-MODEL 1
//   object B8B6C2
//   cylinder <frame: 12 numbers> <radius> <height>
//   nozzle <position: 3 numbers> <direction: 3 numbers>
//   pipe <start connected> <end connected> <radius> <elbow radius>
//   tag L-001
//   size DN 200
//   point <3 numbers>
//   end
//
// Lengths are in millimeters. Text is UTF-8.

// Both return false when the file cannot be written or read; LoadModel leaves
// "scene" untouched in that case.
bool SaveModel(const std::wstring& path, const Scene& scene);
bool LoadModel(const std::wstring& path, Scene& scene);
