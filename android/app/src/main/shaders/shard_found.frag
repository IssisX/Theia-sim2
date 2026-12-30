#version 460
// The same as shard.frag, but nobody lights a rock that another one hides: which one is in front is known by now.
#define FOUND
#define AS_DEEP_AS_DRAWN
#include "shard_look.glsl"
