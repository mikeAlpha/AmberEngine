#pragma once

#include <iosfwd>

bool TryRunSceneCommand(int argc, char** argv, int& outExitCode);
void PrintSceneCommandUsage(std::ostream& output);
