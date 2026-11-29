#include "ExplosionPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <BML/Engine.hpp>
#include <BML/Gameplay.h>
#include <BML/ScriptHelper.h>
#include <BML/Timer.hpp>

// Loaded only for an installed-game regression run. Never registered with CTest:
// the test needs the existing game's behavior graphs and physics resources.
class ExplosionPolicyProbe final : public BML::Mod::Instance {
public:
    static BML::Mod::Definition Define() {
        return {"ExplosionPolicyProbe", "Explosion policy regression", "1.0.0",
                "Ballance TAS Community", "Checks loaded explosion graphs and ordinary debris.",
                BML_VERSION, {}};
    }

    void OnLoad(const BML::Mod::Context &context) override {
        m_Context = BML::Engine::BorrowContext(context).Take();
        if (const char *path = std::getenv("BALLANCE_EXPLOSION_PROBE_LOG")) {
            m_Log = std::fopen(path, "w");
        }
    }

    void OnUnload(const BML::Mod::Context &) override {
        if (m_Log) std::fclose(m_Log);
        m_Log = nullptr;
    }

    void OnPostStartMenu(const BML::Mod::Context &context) override {
        if (!m_Log) return;
        m_LoadLevel = context.Timers().SetTimeoutTicks(5, [this]() {
            int level = 2;
            BML::Engine::FindObjectByName<CKDataArray>(*m_Context, "CurrentLevel")->SetElementValue(0, 0, &level);
            auto *messages = m_Context->GetMessageManager();
            messages->SendMessageSingle(messages->AddMessageType((CKSTRING)"Load Level"), m_Context->GetCurrentLevel());
            messages->SendMessageSingle(messages->AddMessageType((CKSTRING)"Menu_Load"), BML::Engine::FindObjectByName<CKGroup>(*m_Context, "All_Sound"));
            if (auto *black = BML::Engine::FindObjectByName<CK2dEntity>(*m_Context, "M_BlackScreen")) black->Show(CKHIDE);
            auto *exit = ScriptHelper::FindFirstBB(BML::Engine::FindObjectByName<CKBehavior>(*m_Context, "Menu_Main"), "Exit", false, 1, 0);
            exit->ActivateInput(0);
            exit->Activate();
        }).Take();
    }

    void OnPhysicalize(const BML::Mod::Context &context, const BML::Mod::PhysicalizeEvent &event) override {
        if (!m_Log || !m_Started || m_Done) return;
        auto borrowed = BML::Engine::BorrowObject<CK3dEntity>(context, event.Target);
        if (!borrowed || !borrowed.Value()->GetName()) return;
        auto *target = borrowed.Value();
        char prefix[64];
        std::snprintf(prefix, sizeof(prefix), "Ball_%s_piece", m_Types[m_Phase]);
        if (!std::strncmp(target->GetName(), prefix, std::strlen(prefix))) ++m_Spawned;
    }

    void OnProcess(const BML::Mod::Context &context) override {
        BML::Gameplay::State state{sizeof(state)};
        if (!m_Log || m_Done || BML::Gameplay::ReadState(state) != BML_OK ||
            !state.Playing || ++m_Ticks < 4000) return;
        if (!m_Started) {
            CheckGraph(m_Types[m_Phase]);
            char name[64];
            std::snprintf(name, sizeof(name), "Ball_Explosion_%s", m_Types[m_Phase]);
            m_Spawned = 0;
            m_Started = true;
            if (auto *script = BML::Engine::FindObjectByName<CKBehavior>(*m_Context, name)) {
                script->ActivateInput(0);
                script->Activate();
            }
        }
        if (m_Ticks < 4256) return;
        std::fprintf(m_Log, "DEBRIS %s count=%u\n", m_Types[m_Phase], m_Spawned);
        Check(m_Spawned > 0, "ordinary transformation physically creates debris");
        if (++m_Phase == 3) {
            m_Done = true;
            std::fprintf(m_Log, "RESULT checks=%u failures=%u\n", m_Checks, m_Failures);
            std::fflush(m_Log);
            (void)BML::Gameplay::ExitGame(context);
        } else {
            m_Started = false;
            m_Ticks = 3999;
        }
    }

private:
    void Check(bool condition, const char *message) {
        ++m_Checks;
        if (!condition) ++m_Failures;
        std::fprintf(m_Log, "%s %s\n", condition ? "PASS" : "FAIL", message);
        std::fflush(m_Log);
    }

    void CheckGraph(const char *type) {
        char name[64];
        std::snprintf(name, sizeof(name), "Ball_Explosion_%s", type);
        auto *script = BML::Engine::FindObjectByName<CKBehavior>(*m_Context, name);
        Check(script != nullptr, name);
        if (!script) return;
        auto *block = ScriptHelper::FindFirstBB(script, "Set Position");
        Check(block != nullptr, "original Set Position block exists");
        if (!block) return;
        struct Link { CKBehaviorLink *link; CKBehaviorIO *from, *to; };
        std::vector<Link> links;
        for (int i = 0; i < script->GetSubBehaviorLinkCount(); ++i) {
            auto *link = script->GetSubBehaviorLink(i);
            auto *from = link->GetInBehaviorIO();
            auto *to = link->GetOutBehaviorIO();
            if (from && to && (from->GetOwner() == block || to->GetOwner() == block)) {
                links.push_back({link, from, to});
            }
        }
        Check(!links.empty(), "ordinary graph is connected while TAS is idle");
        if (links.empty()) return;
        ExplosionPolicy policy;
        policy.Register(script);
        policy.Register(script);
        auto *context = m_Context;
        const int objects = context->GetObjectCount();
        for (int repeat = 0; repeat < 2; ++repeat) {
            policy.Apply(context, true);
            for (const auto &edge : links) {
                Check(edge.link->GetInBehaviorIO() != edge.from && edge.link->GetOutBehaviorIO() != edge.to,
                      "TAS disconnects both endpoints");
            }
            policy.Apply(context, false);
            for (const auto &edge : links) {
                Check(edge.link->GetInBehaviorIO() == edge.from && edge.link->GetOutBehaviorIO() == edge.to,
                      "ordinary mode restores original endpoints");
            }
        }
        Check(context->GetObjectCount() == objects, "mode switches allocate no engine objects");
        auto &edge = links.front();
        edge.link->SetOutBehaviorIO(script->GetInput(0));
        policy.Apply(context, true);
        Check(edge.link->GetOutBehaviorIO() == script->GetInput(0), "another mod's endpoint edit survives");
        edge.link->SetOutBehaviorIO(edge.to);
        policy.Apply(context, false);
        policy.Forget();
    }

    CKContext *m_Context = nullptr;
    BML::Timer::Registration m_LoadLevel;
    const char *m_Types[3] = {"Wood", "Paper", "Stone"};
    FILE *m_Log = nullptr;
    unsigned m_Checks = 0, m_Failures = 0, m_Ticks = 0, m_Phase = 0, m_Spawned = 0;
    bool m_Started = false, m_Done = false;
};

BML_DEFINE_MOD(ExplosionPolicyProbe, ExplosionPolicyProbe::Define)
