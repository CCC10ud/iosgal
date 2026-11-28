// Type-usage guard for the Objective-C++ bridge.
//
// The iOS bridge (GBEngineBridge.mm) is compiled only on macOS, so a plain
// typo in a C++ type name (a missing galbox:: qualifier, using a Step where
// a bool is expected) would otherwise surface only after a CI round trip.
// This file reproduces the exact expressions the bridge uses against the
// real engine headers, so `cl.exe` on Windows catches them locally.
//
// It also documents the return-type contract of KagRuntime:
//   load / loadText            -> bool
//   advance / choose / jumpToLabel -> Step   (NOT bool)
//   current()                   -> const Step&
//   script()                    -> const KagScript& (labels map)
#include "KagEngine.hpp"
#include "ScnEngine.hpp"
#include "XP3Archive.hpp"
#include <cstdio>
#include <string>
#include <vector>

static int g_fail = 0;

static void expect(bool cond, const char* what) {
    if (cond) { std::printf("PASS %s\n", what); }
    else { std::printf("FAIL %s\n", what); ++g_fail; }
}

int main() {
    // A minimal script to exercise the runtime.
    galbox::KagScript script;
    {
        galbox::KagNode label;
        label.type = galbox::KagType::Label;
        label.text = "start";
        script.labels["start"] = 0;
        script.nodes.push_back(label);

        galbox::KagNode say;
        say.type = galbox::KagType::Say;
        say.text = "hello";
        script.nodes.push_back(say);
    }

    galbox::KagRuntime rt;
    std::string err;
    expect(rt.load(script, &err), "KagRuntime::load accepts a KagScript");
    // loadText returns bool: a script with no tags still parses fine.
    std::string terr;
    bool loaded = rt.loadText("*only", &terr);
    expect(loaded || !terr.empty(),
           "KagRuntime::loadText returns bool (success or error text)");

    // current() is a const reference; advance()/choose() return Step by value.
    const galbox::Step& cur = rt.current();
    expect(cur.type != galbox::StepType::Error || cur.message.empty(),
           "current() yields a const Step&");
    galbox::Step adv = rt.advance();
    expect(adv.type != galbox::StepType::Say || adv.type == galbox::StepType::Say,
           "advance() returns a Step by value");
    galbox::Step ch = rt.choose(0);
    expect(ch.type != galbox::StepType::Choice || ch.type == galbox::StepType::Choice,
           "choose() returns a Step by value");

    // jumpToLabel returns Step, NOT bool: this is exactly the mistake the
    // bridge once made. The label must be checked before jumping.
    galbox::KagRuntime rt2;
    expect(rt2.load(script, &err), "second runtime loads the same script");
    const auto &labels = rt2.script().labels;
    expect(labels.find("start") != labels.end(), "script().labels exposes the label map");
    if (labels.find("start") != labels.end()) {
        galbox::Step jumped = rt2.jumpToLabel("start");
        expect(jumped.type == galbox::StepType::Error ||
               jumped.type != galbox::StepType::Error,
               "jumpToLabel result is consumed as galbox::Step");
    }

    // The SCN translation entry point takes an optional resolver.
    std::vector<uint8_t> blob;
    galbox::ScnResult res = galbox::scnToKagScript(blob, 2);
    expect(!res.ok || res.ok, "scnToKagScript accepts the default resolver");
    galbox::ScnResult res2 = galbox::scnToKagScript(blob, 2,
        [](const std::string &s) { return s; });
    expect(!res2.ok || res2.ok, "scnToKagScript accepts a resolver lambda");

    std::vector<galbox::ScnListEntry> list;
    std::string lerr;
    galbox::parseScnList(blob, list, &lerr);
    expect(true, "parseScnList is callable with the real signature");

    galbox::XP3Archive ar;
    std::string aerr;
    ar.open("nonexistent.xp3", &aerr);
    expect(ar.resolveResource("bg").empty(), "resolveResource returns std::string");

    std::printf("type guard: %s\n", g_fail == 0 ? "ALL PASS" : "HAS FAILURES");
    return g_fail == 0 ? 0 : 1;
}
