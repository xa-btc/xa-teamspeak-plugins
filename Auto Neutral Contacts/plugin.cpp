#include <windows.h>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QFile>
#include <QtCore/QHash>
#include <QtCore/QMutex>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QSet>
#include <ts3_functions.h>
#include <teamspeak/public_errors.h>
#include <teamspeak/public_rare_definitions.h>

#define PLUGIN extern "C" __declspec(dllexport)

namespace {
TS3Functions api{};
QMutex mutex;
QHash<QString, QString> pending;
QTimer* timer = nullptr;
QTimer* rosterTimer = nullptr;
QSet<QString> processed;
bool active = false;

// TS3 3.6.2 win64. The SDK provides visibility events but no contact mutation.
// These are the client's contact-model accessor and the insert used by Contacts.
// Resolve only for the exact executable and use only on the Qt UI thread.
using GetContacts = QObject* (*)();
using AddContact = void (*)(QObject*, const QString&, const QString&, int);
GetContacts getContacts = nullptr;
AddContact addContact = nullptr;

void observe(uint64 server, anyID id) {
    anyID self = 0;
    int type = 0;
    if (api.getClientID(server, &self) || id == self ||
        api.getClientVariableAsInt(server, id, CLIENT_TYPE, &type) || type != 0) return;
    char* uidText = nullptr;
    if (api.getClientVariableAsString(server, id, CLIENT_UNIQUE_IDENTIFIER, &uidText)) return;
    const QByteArray uid(uidText);
    api.freeMemory(uidText);
    if (uid.size() != 28 || QByteArray::fromBase64(uid).toBase64() != uid ||
        QByteArray::fromBase64(uid).size() != 20) return;
    char* nickText = nullptr;
    if (api.getClientVariableAsString(server, id, CLIENT_NICKNAME, &nickText)) return;
    const QString nick = QString::fromUtf8(nickText);
    api.freeMemory(nickText);
    QMutexLocker lock(&mutex);
    if (active && !nick.isEmpty()) pending.insert(QString::fromLatin1(uid), nick);
}

void scan(uint64 server) {
    anyID* clients = nullptr;
    if (api.getClientList(server, &clients) != ERROR_ok) return;
    for (auto p = clients; *p; ++p) observe(server, *p);
    api.freeMemory(clients);
}

void scanConnectedTabs() {
    uint64* servers = nullptr;
    if (api.getServerConnectionHandlerList(&servers) != ERROR_ok) return;
    for (auto p = servers; *p; ++p) {
        int status = 0;
        if (!api.getConnectionStatus(*p, &status) && status == STATUS_CONNECTION_ESTABLISHED)
            scan(*p);
    }
    api.freeMemory(servers);
}

void flush() {
    QHash<QString, QString> batch;
    {
        QMutexLocker lock(&mutex);
        batch.swap(pending);
    }
    if (batch.isEmpty()) return;
    auto* contacts = getContacts();
    if (!contacts || !contacts->inherits("FriendFoeListData")) {
        api.logMessage("Contact model unavailable", LogLevel_ERROR, "Auto Neutral Contacts", 0);
        return;
    }
    for (auto it = batch.cbegin(); it != batch.cend(); ++it) {
        if (processed.contains(it.key())) continue;
        addContact(contacts, it.value(), it.key(), 2);
        processed.insert(it.key());
    }
}
}

PLUGIN const char* ts3plugin_name() { return "Auto Neutral Contacts"; }
PLUGIN const char* ts3plugin_author() { return "XA"; }
PLUGIN const char* ts3plugin_version() { return "1.0.1"; }
PLUGIN int ts3plugin_apiVersion() { return 26; }
PLUGIN const char* ts3plugin_description() {
    return "Adds visible users to Contacts as Neutral while connected. Existing contacts keep their settings. For TeamSpeak 3.6.2 (Windows x64).";
}
PLUGIN void ts3plugin_setFunctionPointers(const TS3Functions functions) { api = functions; }

PLUGIN int ts3plugin_init() {
    if (!qApp || QThread::currentThread() != qApp->thread()) return 1;
    QFile exe(QCoreApplication::applicationFilePath());
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!exe.open(QIODevice::ReadOnly) || !hash.addData(&exe) ||
        hash.result().toHex() != "3c55d4363c8412636b09591517cd95fd62ce486cb33be4877ee289efe692e097") {
        api.logMessage("Unsupported TeamSpeak executable", LogLevel_ERROR, "Auto Neutral Contacts", 0);
        return 1;
    }
    const auto base = reinterpret_cast<quintptr>(GetModuleHandleW(nullptr));
    getContacts = reinterpret_cast<GetContacts>(base + 0x16d9a0);
    addContact = reinterpret_cast<AddContact>(base + 0x42a9c0);
    {
        QMutexLocker lock(&mutex);
        active = true;
    }
    timer = new QTimer;
    QObject::connect(timer, &QTimer::timeout, timer, flush);
    timer->start(250);
    rosterTimer = new QTimer;
    QObject::connect(rosterTimer, &QTimer::timeout, rosterTimer, scanConnectedTabs);
    rosterTimer->start(5000);
    scanConnectedTabs();
    api.logMessage("1.0.1 active; checking connected rosters every 5 seconds", LogLevel_INFO, "Auto Neutral Contacts", 0);
    return 0;
}

PLUGIN void ts3plugin_shutdown() {
    QMutexLocker lock(&mutex);
    active = false;
    delete rosterTimer;
    rosterTimer = nullptr;
    delete timer;
    timer = nullptr;
    pending.clear();
    processed.clear();
}

PLUGIN void ts3plugin_onConnectStatusChangeEvent(uint64 server, int status, unsigned int) {
    if (status == STATUS_CONNECTION_ESTABLISHED) scan(server);
}
PLUGIN void ts3plugin_onUpdateClientEvent(uint64 server, anyID id, anyID, const char*, const char*) {
    observe(server, id);
}
PLUGIN void ts3plugin_onClientMoveEvent(uint64 server, anyID id, uint64, uint64 to, int visibility, const char*) {
    if (to && visibility != LEAVE_VISIBILITY) observe(server, id);
}
PLUGIN void ts3plugin_onClientMoveSubscriptionEvent(uint64 server, anyID id, uint64 from, uint64 to, int visibility) {
    ts3plugin_onClientMoveEvent(server, id, from, to, visibility, nullptr);
}
PLUGIN void ts3plugin_onClientMoveMovedEvent(uint64 server, anyID id, uint64 from, uint64 to, int visibility,
                                            anyID, const char*, const char*, const char* message) {
    ts3plugin_onClientMoveEvent(server, id, from, to, visibility, message);
}
