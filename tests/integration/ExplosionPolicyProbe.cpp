#include "ExplosionPolicy.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <BML/ScriptHelper.h>

// Loaded only for an installed-game regression run. Never registered with CTest:
// the test needs the existing game's behavior graphs and physics resources.
class ExplosionPolicyProbe : public IMod {
public:
    explicit ExplosionPolicyProbe(IBML *bml) : IMod(bml) {}
    const char *GetID() override { return "ExplosionPolicyProbe"; }
    const char *GetVersion() override { return "1"; }
    const char *GetName() override { return "Explosion policy regression"; }
    const char *GetAuthor() override { return "Ballance TAS Community"; }
    const char *GetDescription() override { return "Checks loaded explosion graphs and ordinary debris."; }
    DECLARE_BML_VERSION;

    void OnLoad() override {
        if (const char *path = std::getenv("BALLANCE_EXPLOSION_PROBE_LOG")) {
            m_Log = std::fopen(path, "w");
        }
    }

    void OnUnload() override {
        if (m_Log) std::fclose(m_Log);
        m_Log = nullptr;
    }

    void OnPostStartMenu() override {
        if (!m_Log) return;
        m_BML->AddTimer(CKDWORD(5), [this]() {
            auto *context = m_BML->GetCKContext();
            int level = 2;
            m_BML->GetArrayByName("CurrentLevel")->SetElementValue(0, 0, &level);
            auto *messages = context->GetMessageManager();
            messages->SendMessageSingle(messages->AddMessageType((CKSTRING)"Load Level"), context->GetCurrentLevel());
            messages->SendMessageSingle(messages->AddMessageType((CKSTRING)"Menu_Load"), m_BML->GetGroupByName("All_Sound"));
            if (auto *black = m_BML->Get2dEntityByName("M_BlackScreen")) black->Show(CKHIDE);
            auto *exit = ScriptHelper::FindFirstBB(m_BML->GetScriptByName("Menu_Main"), "Exit", false, 1, 0);
            exit->ActivateInput(0);
            exit->Activate();
        });
    }

    void OnPhysicalize(CK3dEntity *target, CKBOOL, float, float, float, const char *, CKBOOL, CKBOOL, CKBOOL,
                       float, float, const char *, VxVector, int, CKMesh **, int, VxVector *, float *, int,
                       CKMesh **) override {
        if (!m_Log || !m_Started || m_Done || !target || !target->GetName()) return;
        char prefix[64];
        std::snprintf(prefix, sizeof(prefix), "Ball_%s_piece", m_Types[m_Phase]);
        if (!std::strncmp(target->GetName(), prefix, std::strlen(prefix))) ++m_Spawned;
    }

    void OnProcess() override {
        if (!m_Log || m_Done || !m_BML->IsPlaying() || ++m_Ticks < 4000) return;
        if (!m_Started) {
            CheckGraph(m_Types[m_Phase]);
            char name[64];
            std::snprintf(name, sizeof(name), "Ball_Explosion_%s", m_Types[m_Phase]);
            m_Spawned = 0;
            m_Started = true;
            if (auto *script = m_BML->GetScriptByName(name)) {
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
            m_BML->ExitGame();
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
        auto *script = m_BML->GetScriptByName(name);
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
        auto *context = m_BML->GetCKContext();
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

    const char *m_Types[3] = {"Wood", "Paper", "Stone"};
    FILE *m_Log = nullptr;
    unsigned m_Checks = 0, m_Failures = 0, m_Ticks = 0, m_Phase = 0, m_Spawned = 0;
    bool m_Started = false, m_Done = false;
};

MOD_EXPORT IMod *BMLEntry(IBML *bml) { return new ExplosionPolicyProbe(bml); }
MOD_EXPORT void BMLExit(IMod *mod) { delete mod; }
