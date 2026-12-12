#include "fixture_assertions.h"
#include "../provider_panel.h"

using namespace editorapp::provider;

struct Fixture
{
    bool listed = true;
    unsigned submits = 0;
    std::vector<Receipt> receipts;
    std::optional<Request> last;

    static Transport Hooks(Fixture* fixture)
    {
        return {
            fixture,
            [](void* raw) -> std::vector<std::string> {
                return static_cast<Fixture*>(raw)->listed ? std::vector<std::string>{"demo.mod"} : std::vector<std::string>{};
            },
            [](void*, const std::string& owner) -> std::optional<std::vector<Snapshot>> {
                return std::vector<Snapshot>{{{owner,"settings",1,0},
                    {{{"u64",Type::Unsigned,true},Automatic{},uint64_t(10),uint64_t(4),"default",""}}}};
            },
            [](void* raw, const Request& request, std::string&) {
                auto& f = *static_cast<Fixture*>(raw);
                f.last = request;
                ++f.submits;
                return true;
            },
            [](void* raw) { return std::exchange(static_cast<Fixture*>(raw)->receipts, {}); }
        };
    }
};

int main()
{
    Panel panel;
    panel.Tick();
    assert(!panel.Available("demo.mod") && !panel.Open("demo.mod"));
    Fixture fixture;
    panel.Bind(Fixture::Hooks(&fixture));
    panel.Tick();
    assert(panel.Open("demo.mod") && !panel.Open("other.mod"));
    panel.Tick();
    Group* group = panel.Find("settings");
    assert(group && group->Get("u64"));
    assert(!Parse(Type::Unsigned, "-1") && !Parse(Type::Real, "NaN"));
    assert(!Parse(Type::Signed, "1e2") && !Parse(Type::Unsigned, "18446744073709551616"));
    assert(Text(*Parse(Type::Unsigned, "18446744073709551615"))=="18446744073709551615");
    assert(group->Stage("u64", *Parse(Type::Unsigned, "0")));
    assert(!panel.Queue("demo.mod", "settings", 99));
    assert(panel.Queue("demo.mod", "settings", 1));
    assert(!panel.Queue("settings"));
    assert(fixture.submits == 0);
    panel.Tick();
    assert(fixture.submits == 1 && fixture.last);
    const Request& req = *fixture.last;
    assert(Text(req.edits.at("u64"))=="0");
    panel.Close();
    fixture.receipts.emplace_back(Result{req.ticket,req.expected,Outcome::Applied,Timing::NextUse,Persistence::Failed,
        Snapshot{{"demo.mod","settings",1,1}, {{{"u64",Type::Unsigned,true},uint64_t(0),uint64_t(10),uint64_t(4),"default",""}}}});
    panel.Tick();
    assert(panel.Open("demo.mod"));
    assert(Text(panel.Find("settings")->Get("u64")->effective)=="10");
    assert(Text(panel.Find("settings")->Get("u64")->configured)=="0");
    assert(panel.Find("settings")->LastPersistence()==Persistence::Failed);
    fixture.listed = false;
    panel.Tick();
    assert(!panel.Available("demo.mod") && panel.Owner().empty());
}
