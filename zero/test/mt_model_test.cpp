// Meshtastic nodes in the model: listed as contacts, DMs land in their own chat, delivery answers are matched.
#define private public
#include "zero_model.h"
#undef private
#include <cstdio>
using namespace hz;
struct U : hx::Ui {
    int msgs = 0, dmMsgs = 0, delivered = 0;
    void onMessage(const hx::Message &m) override { msgs++; if (m.conv.dm && m.conv.key[0] == 'M') dmMsgs++; }
    void onDelivered(uint32_t, bool ok) override { delivered += ok; }
    void onPacket(const hx::Packet &) override {}
    void onContactsChanged() override {}
    void toast(const char *) override {}
};
int main() {
    int fails = 0;
    ZeroModel m("/tmp/hz-mt-test");
    m.addLink("mt0", "mt-serial:/dev/null");
    U u; m.setUi(&u); m.mtSelf = 0x0badf00d;
    MtNodeInfo ni; ni.num = 0x22222222; ni.longName = "Dave V4-R8"; ni.hasPos = true; ni.lat = 38620000; ni.lon = -121300000; ni.role = 2;
    m.onMtNode(0, ni);
    hx::Contact c;
    fails += !(m.contactCount() == 1 && m.contactAt(0, c) && !strcmp(c.name, "MT Dave V4-R8") && c.hasPos && c.type == hx::NodeType::Repeater);
    MtPacket p; p.from = 0x22222222; p.to = 0x0badf00d; p.port = 1; p.text = "hi"; p.hops = 1;
    m.onMtPacket(0, p);
    fails += !(u.dmMsgs == 1);
    // our own node number never becomes a contact; MQTT-only senders don't either
    MtNodeInfo me; me.num = 0x0badf00d; m.onMtNode(0, me);
    MtPacket q; q.from = 0x33333333; q.viaMqtt = true; q.port = 3; m.onMtPacket(0, q);
    fails += !(m.contactCount() == 1);
    // a delivery answer for a DM we "sent"
    m.mtAcks.push_back({0x1234, 77, 999999});
    MtPacket a; a.from = 0x22222222; a.to = 0x0badf00d; a.port = 5; a.requestId = 0x1234; a.routingError = 0;
    m.onMtPacket(0, a);
    fails += !(u.delivered == 1 && m.mtAcks.empty());
    printf(fails ? "%d FAILED\n" : "mt model tests: ok\n", fails);
    return fails ? 1 : 0;
}
