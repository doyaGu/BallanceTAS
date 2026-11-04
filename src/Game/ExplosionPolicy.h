#pragma once

#include <BML/BMLAll.h>

#include <vector>

// Disconnect transformation debris only while a TAS owns the level's input.
// Keep the original endpoints so ordinary play can use the loaded graphs again.
class ExplosionPolicy {
public:
    void Register(CKBehavior *script);
    void Apply(CKContext *context, bool active);
    // The engine can destroy the world before unloading mods.
    void Forget();

private:
    struct Object {
        CK_ID id;
        CKObject *pointer;

        explicit Object(CKObject *object);
        bool IsLive(CKContext *context) const;
    };

    struct Edge {
        Object link, from, to, blockedFrom, blockedTo;
    };

    struct Script {
        Object block;
        std::vector<Edge> edges;
    };

    std::vector<Script> m_Scripts;
};
