#pragma once
#include <cstdint>
// Original menu IDs must never be cast to this application's command enum.
int nppCommandId(int64_t id);
unsigned nppEditorMessage(int64_t id);
