#pragma once

// PhysicsRT_GetStateApi v1. Manager and entity pointers are opaque handles.
// Keep this layout in sync with physics_RT's public PhysicsState.h.
struct PhysicsRTStateApi {
    unsigned int size;
    unsigned int version;
    void (__cdecl *reset_time)(void *manager, float delta_ms);
    void (__cdecl *read_baseline)(void *manager, float *factor, short *movement_check, int *seed);
    void (__cdecl *restore_baseline)(void *manager, float factor, short movement_check, int seed);
    void (__cdecl *set_time_factor)(void *manager, float factor);
    int (__cdecl *read_velocity)(void *manager, void *entity, float *linear, float *angular);
    int (__cdecl *is_sleeping)(void *manager, void *entity);
    void (__cdecl *set_seed)(int seed);
    int (__cdecl *read_seed)();
    float (__cdecl *random)();
};

using PhysicsRTGetStateApi = const PhysicsRTStateApi *(__cdecl *)(unsigned int version);
