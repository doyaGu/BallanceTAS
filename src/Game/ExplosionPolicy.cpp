#include "ExplosionPolicy.h"

#include <cstring>
#include <utility>

#include <BML/ScriptHelper.h>

ExplosionPolicy::Object::Object(CKObject *object)
    : id(object ? object->GetID() : 0), pointer(object) {}

bool ExplosionPolicy::Object::IsLive(CKContext *context) const {
    return pointer && context->GetObject(id) == pointer;
}

void ExplosionPolicy::Register(CKBehavior *script) {
    if (!script || !script->GetName()) return;
    const char *name = script->GetName();
    if (std::strcmp(name, "Ball_Explosion_Wood") &&
        std::strcmp(name, "Ball_Explosion_Paper") &&
        std::strcmp(name, "Ball_Explosion_Stone")) return;

    auto *block = ScriptHelper::FindFirstBB(script, "Set Position");
    if (!block) return;
    auto *context = script->GetCKContext();
    for (const auto &entry : m_Scripts) {
        if (entry.block.IsLive(context) && entry.block.pointer == block) return;
    }

    Script entry{Object(block), {}};
    for (int i = 0; i < script->GetSubBehaviorLinkCount(); ++i) {
        auto *link = script->GetSubBehaviorLink(i);
        auto *from = link->GetInBehaviorIO();
        auto *to = link->GetOutBehaviorIO();
        if (!from || !to || (from->GetOwner() != block && to->GetOwner() != block)) continue;

        // Allocate the existing ScriptHelper sink at load time, as DeleteBB did.
        // Switching playback modes must not allocate objects in the live world.
        ScriptHelper::DeleteLink(script, link);
        entry.edges.push_back({Object(link), Object(from), Object(to),
                               Object(link->GetInBehaviorIO()), Object(link->GetOutBehaviorIO())});
        link->SetInBehaviorIO(from);
        link->SetOutBehaviorIO(to);
    }
    m_Scripts.push_back(std::move(entry));
}

void ExplosionPolicy::Apply(CKContext *context, bool active) {
    if (!context) return;
    for (auto it = m_Scripts.begin(); it != m_Scripts.end();) {
        if (!it->block.IsLive(context)) {
            it = m_Scripts.erase(it);
            continue;
        }
        for (const auto &edge : it->edges) {
            if (!edge.link.IsLive(context) || !edge.from.IsLive(context) || !edge.to.IsLive(context) ||
                !edge.blockedFrom.IsLive(context) || !edge.blockedTo.IsLive(context)) continue;
            auto *link = static_cast<CKBehaviorLink *>(edge.link.pointer);
            const bool normal = link->GetInBehaviorIO() == edge.from.pointer &&
                                link->GetOutBehaviorIO() == edge.to.pointer;
            const bool blocked = link->GetInBehaviorIO() == edge.blockedFrom.pointer &&
                                 link->GetOutBehaviorIO() == edge.blockedTo.pointer;
            // Preserve endpoint changes made by another mod.
            if ((active && normal) || (!active && blocked)) {
                link->SetInBehaviorIO(static_cast<CKBehaviorIO *>((active ? edge.blockedFrom : edge.from).pointer));
                link->SetOutBehaviorIO(static_cast<CKBehaviorIO *>((active ? edge.blockedTo : edge.to).pointer));
            }
        }
        if (active) static_cast<CKBehavior *>(it->block.pointer)->Activate(FALSE);
        ++it;
    }
}

void ExplosionPolicy::Forget() {
    m_Scripts.clear();
}
