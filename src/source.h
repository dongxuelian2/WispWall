#pragma once

enum class Kind { None, Image, Video, Animation, Web, Scene, Pendulum, Elements };

struct Source {
    Kind kind = Kind::None;
    wchar_t path[1024]{};
};

// The caller initializes WinRT. Returns nullptr on success, otherwise a
// static diagnostic. Manifest references can resolve only to local assets.
const wchar_t* ResolveSource(const wchar_t* input, Source& out);
bool IsPointScene(const Source& source);
