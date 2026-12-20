// Build & run: tools/nettest/run.sh
// Phase-0 transport test: IPureServer + 2x IPureClient over real ENet sockets, no game data.
#include "xrCore/xrCore.h"
#include "xrNetServer/enet/NET_Server.h"
#include "xrNetServer/enet/NET_Client.h"
#include "xrNetServer/NET_Messages.h"
#include <atomic>
#include <thread>
#include <cstdio>

static std::atomic<int> sv_got{0}, cl_got{0}, failures{0};
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } else { printf("ok: " __VA_ARGS__); printf("\n"); } } while (0)

class TestServer : public IPureServer
{
public:
    TestServer(CTimer* t) : IPureServer(t) {}
    IClient* new_client(SClientConnectData* d) override
    {
        IClient* c = client_Create();
        c->ID = d->clientID; c->name = d->name; c->server = this;
        u32 port = 0; GetClientAddress(c->ID, c->m_cAddress, &port); c->m_dwPort = port;
        c->flags.bConnected = TRUE;
        net_players.AddNewClient(c);
        if (!SV_Client) SV_Client = c;
        MSYS_CONFIG cfg; cfg.sign1 = 0x12071980; cfg.sign2 = 0x26111975;
        SendTo_LL(c->ID, &cfg, sizeof(cfg), net_flags(TRUE, TRUE, TRUE, TRUE)); c->FlushSendBuffer(0);
        printf("server: new client 0x%08x name=%s addr=%s:%u\n", c->ID.value(), d->name, c->m_cAddress.to_string().c_str(), port);
        return c;
    }
    u32 OnMessage(NET_Packet& P, ClientID sender) override
    {
        u16 type; P.r_begin(type); u32 v = P.r_u32();
        printf("server: msg type=%u val=%u from 0x%08x (size %u)\n", type, v, sender.value(), P.B.count);
        sv_got++;
        // echo back +1000 to the sender, and broadcast to everyone
        NET_Packet R; R.w_begin(type); R.w_u32(v + 1000); SendTo(sender, R, net_flags(TRUE, TRUE));
        return 0;
    }
    // like xrServer::SendTo_LL: everything goes through the per-client multipacket buffer
    void SendTo_LL(ClientID ID, void* data, u32 size, u32 f = 0x0008, u32 t = 0) override { IPureServer::SendTo_Buf(ID, data, size, f, t); }
    IClient* client_Create() override { return xr_new<IClient>(device_timer); }
    void client_Replicate() override {}
    void client_Destroy(IClient* C) override { net_players.FindAndEraseClient(ClientIdSearchPredicate(C->ID)); xr_delete(C); printf("server: destroyed client\n"); }
    IServerGameState* GetGameState() override { return nullptr; }
    u16 PerformIDgen(u16 ID) override { return ID; }
    void FreeID(u16, u32) override {}
    CSE_Abstract* entity_Create(pcstr) override { return nullptr; }
    void entity_Destroy(CSE_Abstract*&) override {}
    void Perform_destroy(CSE_Abstract*, u32) override {}
    CSE_Abstract* Process_spawn(NET_Packet&, ClientID, bool, CSE_Abstract*) override { return nullptr; }
    u32 Clients() { return GetClientsCount(); }
    void Kick(u32 idx) {}
};

class TestClient : public IPureClient
{
public:
    const char* tag;
    TestClient(CTimer* t, const char* n) : IPureClient(t), tag(n) {}
    void OnInvalidPassword() override { printf("%s: invalid password\n", tag); }
    void OnSessionFull() override { printf("%s: session full\n", tag); }
    void OnConnectRejected() override { printf("%s: rejected\n", tag); }
    void OnSessionTerminate(pcstr r) override { printf("%s: terminated: %s\n", tag, r); }
    int Drain()
    {
        int n = 0;
        StartProcessQueue(); while (NET_Packet* P = net_msg_Retreive())
        {
            u16 type; P->r_begin(type); u32 v = P->r_u32();
            printf("%s: got type=%u val=%u\n", tag, type, v); n++; cl_got++;
            net_msg_Release();
        }
        EndProcessQueue();
        return n;
    }
};

static void pump(TestClient** cls, int n, int ms)
{
    for (int t = 0; t < ms; t += 10) { std::this_thread::sleep_for(std::chrono::milliseconds(10)); for (int i = 0; i < n; i++) cls[i]->Drain(); }
}

int main(int argc, char** argv)
{
    Core.Initialize("nettest", nullptr, true, "fsgame.ltx");
    CTimer timer; timer.Start();
    TestServer sv(&timer);
    GameDescriptionData gd{};
    xr_strcpy(gd.map_name, "mp_pool"); xr_strcpy(gd.map_version, "1.0");
    auto r = sv.Connect("test/portsv=5455/maxplayers=2", gd);
    CHECK(r == IPureServer::ErrNoError, "server listening on %d", sv.GetPort());

    TestClient a(&timer, "clientA"), b(&timer, "clientB"), c(&timer, "clientC");
    CHECK(a.Connect("127.0.0.1/port=5455/name=alice"), "clientA connect() returned");
    CHECK(b.Connect("localhost/port=5455/name=bob"), "clientB connect() returned");
    TestClient* cls[] = {&a, &b};
    for (int t = 0; t < 50; t++) { sv.Flush_Clients_Buffers(); pump(cls, 2, 10); }
    CHECK(a.net_isCompleted_Connect(), "clientA got MSYS_CONFIG");
    CHECK(b.net_isCompleted_Connect(), "clientB got MSYS_CONFIG");
    CHECK(!xr_strcmp(a.get_net_DescriptionData().map_name, "mp_pool") && !xr_strcmp(b.get_net_DescriptionData().map_version, "1.0"),
        "clients know the map (%s %s)", a.get_net_DescriptionData().map_name, b.get_net_DescriptionData().map_version);
    CHECK(sv.Clients() == 2, "server has 2 clients (%u)", sv.Clients());

    // third client must be refused: maxplayers=2
    bool cok = c.Connect("127.0.0.1/port=5455/name=carol");
    pump(cls, 2, 300);
    CHECK(!cok || !c.net_isCompleted_Connect(), "clientC refused (server full)");

    // messages both directions
    for (u32 i = 1; i <= 50; i++) { NET_Packet P; P.w_begin(42); P.w_u32(i); a.Send(P, net_flags(TRUE, TRUE)); }
    { NET_Packet P; P.w_begin(43); P.w_u32(7); b.Send(P, net_flags(FALSE)); }
    for (int t = 0; t < 100; t++) { a.Flush_Send_Buffer(); b.Flush_Send_Buffer(); sv.Flush_Clients_Buffers(); pump(cls, 2, 10); }
    CHECK(sv_got == 51, "server received 51 messages (%d)", sv_got.load());
    CHECK(cl_got == 51, "clients received 51 echoes (%d)", cl_got.load());

    // broadcast big reliable packet (> MTU) to check fragmentation
    { NET_Packet P; P.w_begin(44); P.w_u32(99); for (int i = 0; i < 3000; i++) P.w_u8(u8(i)); sv.SendBroadcast(ClientID(), P, net_flags(TRUE, TRUE)); }
    sv.Flush_Clients_Buffers();
    int before = cl_got; pump(cls, 2, 500);
    CHECK(cl_got - before == 2, "both clients got 3KB broadcast (%d)", cl_got - before);

    // time sync
    a.net_Syncronize(); pump(cls, 2, 3000);
    CHECK(a.net_isCompleted_Sync(), "clientA time synchronised, delta=%u", a.timeServer_Delta());

    // disconnect one client
    b.Disconnect(); pump(cls, 1, 1000);
    CHECK(sv.Clients() == 1, "server sees clientB gone (%u)", sv.Clients());

    a.Disconnect(); sv.Disconnect();
    printf("\n%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures.load());
    Core._destroy();
    return failures ? 1 : 0;
}
