#pragma once

#include "source.h"

// Owned by the settings window. Allocate on the heap, not the UI thread stack.
class Library {
    Source removed{};
    int removedAt = -1;

public:
    static constexpr int limit = 512;
    int count = 0;
    int sort = 0;
    Source items[limit]{};

    int Find(const wchar_t* path) const;
    int Add(const Source& src);
    bool Move(int from, int to);
    bool Remove(int i);
    bool CanUndo() const;
    int Undo();
    int Restore();

    // Missing file means first use. Malformed files leave the live list intact.
    bool Load(const wchar_t* overridePath = nullptr);
    bool Save(const wchar_t* overridePath = nullptr) const;
};
