#include "charts.h"
#include <QtWidgets/QtWidgets>
#include <ts3_functions.h>
#include <teamspeak/public_rare_definitions.h>
#include <algorithm>
#include <memory>
#include <functional>
#include <cstdlib>

#include "webhook.h"

#define EXPORT extern "C" __declspec(dllexport)
namespace {
TS3Functions api{};
std::unique_ptr<Store> store;
QMutex gate;
QObject* owner=nullptr;
QString settingsPath;
QUrl webhook;
QNetworkAccessManager* network=nullptr;
QMap<QPair<QString,QString>,qint64> nextReport;
qint64 webhookRetryAt=0;
int speakingLimit=10,textLimit=10,connectedLimit=20;
int readLimit(QSettings& settings,const QString& key,int fallback){
    int value=settings.value(key,fallback).toInt();
    return value==10 || value==20?value:fallback;
}
QSet<QString> admins,excluded;
QString textBridge,voiceBridge;
QMap<uint64,Room> rooms;
QPointer<QDialog> panel;

struct Moment {qint64 tick; QDateTime wall;};
Moment now() {
    QElapsedTimer clock; clock.start();
    return {clock.msecsSinceReference(),QDateTime::currentDateTime()};
}
void logError(QString s){api.logMessage(s.toUtf8(),LogLevel_ERROR,"Activity Tracking",0);}
void guarded(const std::function<void()>& f) {
    try {f();} catch(const std::exception& e){logError(QString::fromUtf8(e.what()));}
}
void post(std::function<void()> f){
    QMutexLocker lock(&gate);
    if(owner) QMetaObject::invokeMethod(owner,[f]{guarded(f);},Qt::QueuedConnection);
}
QString take(unsigned e,char* s){
    if(e || !s)return {};
    auto value=QString::fromUtf8(s);api.freeMemory(s);return value;
}
QString clientField(uint64 s,anyID c,size_t key){
    char* value=nullptr;auto e=api.getClientVariableAsString(s,c,key,&value);return take(e,value);
}
Room location(uint64 s){
    anyID me=0;uint64 channel=0;int status=0;
    if(api.getConnectionStatus(s,&status)||status!=STATUS_CONNECTION_ESTABLISHED||
       api.getClientID(s,&me)||api.getChannelOfClient(s,me,&channel)||!channel)return {};
    char* value=nullptr;
    auto e=api.getServerVariableAsString(s,VIRTUALSERVER_UNIQUE_IDENTIFIER,&value);
    auto server=take(e,value);
    value=nullptr;e=api.getChannelVariableAsString(s,channel,CHANNEL_NAME,&value);
    return {server,QString::number(channel),take(e,value)};
}
bool isUid(const QString& id){
    auto b=id.toLatin1(),raw=QByteArray::fromBase64(b);
    return raw.size()==20 && raw.toBase64()==b;
}
struct Speech { Room room; Total person; Moment last; };
using Speaker=QPair<uint64,anyID>;
QMap<Speaker,Speech> talking;
void checkpoint(Speech& a,Moment end) {
    qint64 remaining=end.tick-a.last.tick;
    if(remaining<=0)return;
    while(remaining>0){
        auto midnight=QDateTime(a.last.wall.date().addDays(1),QTime(0,0),Qt::LocalTime);
        auto length=qMin(remaining,qMax<qint64>(1,a.last.wall.msecsTo(midnight)));
        Total delta=a.person;delta.ms=length;
        store->add(a.room,a.last.wall.date(),delta,a.last.wall);
        a.last.tick+=length;a.last.wall=a.last.wall.addMSecs(length);
        remaining-=length;
    }
    a.last.wall=end.wall;
}
void stop(Speaker key,Moment at){
    auto it=talking.find(key);
    if(it==talking.end())return;
    checkpoint(it.value(),at);talking.erase(it);
}
void stopTab(uint64 s,Moment at){
    for(auto key:talking.keys())if(key.first==s)stop(key,at);
}
QMap<Speaker,Stay> activeStays;
void finishStay(Speaker key,Moment at){
    auto it=activeStays.find(key);
    if(it==activeStays.end())return;
    const auto end=at.wall.toMSecsSinceEpoch();
    if(end>=it->end && end-it->end<=20000)it->end=end;
    store->saveStays({it.value()});activeStays.erase(it);
}
void sync(uint64 s,const Room& r,Moment at){
    auto old=rooms.value(s);
    if(!(old==r)){
        stopTab(s,at);
        for(auto key:activeStays.keys())if(key.first==s)finishStay(key,at);
    }
    if(!r.valid()){rooms.remove(s);return;}
    if(!(old==r)||old.name!=r.name){store->room(r);rooms[s]=r;}
}
bool primary(uint64 s,const Room& r){
    for(auto it=rooms.cbegin();it!=rooms.cend();++it)
        if(it.value()==r)return it.key()==s;
    return false;
}
struct Roster {
    Room room;
    QStringList names;
    qint64 minute=-1;
    int peak=-1;
};
QMap<uint64,Roster> rosters;
void updateRosters(Moment at){
    QMap<Speaker,Stay> observed;
    auto stamp=at.wall.toMSecsSinceEpoch();
    for(auto s:rosters.keys())
        if(!rooms.contains(s)||!primary(s,rooms[s]))rosters.remove(s);
    for(auto it=rooms.cbegin();it!=rooms.cend();++it){
        auto s=it.key();
        const auto& r=it.value();
        if(!primary(s,r))continue;
        anyID* ids=nullptr;
        if(api.getChannelClientList(s,r.channel.toULongLong(),&ids)||!ids){rosters.remove(s);continue;}
        QStringList names;
        for(auto id=ids;*id;++id){
            int kind=0;
            if(!api.getClientVariableAsInt(s,*id,CLIENT_TYPE,&kind) && kind!=0)continue;
            auto name=clientField(s,*id,CLIENT_NICKNAME);
            auto uid=clientField(s,*id,CLIENT_UNIQUE_IDENTIFIER);
            if(isUid(uid) && !excluded.contains(uid)){
                const Speaker key{s,*id};
                auto visit=activeStays.value(key);
                if(visit.key.isEmpty() || visit.uid!=uid || !(visit.room==r) || stamp<visit.end || stamp-visit.end>20000)
                    visit={QUuid::createUuid().toString(QUuid::Id128),uid,name,r,stamp,stamp};
                visit.end=stamp;if(!name.isEmpty())visit.name=name;
                observed.insert(key,visit);
            }
            names.append(name.isEmpty()?QString("Client #%1").arg(*id):name);
        }
        api.freeMemory(ids);
        names.sort(Qt::CaseInsensitive);
        auto& roster=rosters[s];
        auto minute=at.wall.toSecsSinceEpoch()/60;
        if(!(roster.room==r)||minute!=roster.minute||names.size()>roster.peak){
            store->sample(r,minute,names.size());
            roster.peak=names.size();
            roster.minute=minute;
        }
        roster.room=r;
        roster.names=names;
    }
    store->saveStays(observed.values());
    activeStays.swap(observed);
}
const Roster* rosterFor(const Room& r){
    for(auto it=rosters.cbegin();it!=rosters.cend();++it)
        if(it->room==r && rooms.value(it.key())==r)return &it.value();
    return nullptr;
}
void tick(){
    auto at=now();uint64* handlers=nullptr;
    if(!api.getServerConnectionHandlerList(&handlers)){
        QSet<uint64> present;
        for(auto h=handlers;*h;++h)present.insert(*h);
        api.freeMemory(handlers);
        for(auto s:rooms.keys())if(!present.contains(s))sync(s,{},at);
        for(auto s:present)sync(s,location(s),at);
        updateRosters(at);
    }
    else {rosters.clear();activeStays.clear();}
    for(auto key:talking.keys()){
        auto& a=talking[key];uint64 channel=0;
        if(!primary(key.first,a.room)||api.getChannelOfClient(key.first,key.second,&channel)||
           QString::number(channel)!=a.room.channel||clientField(key.first,key.second,CLIENT_UNIQUE_IDENTIFIER)!=a.person.uid)
            stop(key,at);
        else checkpoint(a,at);
    }
}
void voice(uint64 s,anyID id,int status,bool whisper,Moment at,const Room& r,const QString& uid,const QString& nick){
    Speaker key{s,id};
    if(status!=STATUS_TALKING || whisper){stop(key,at);return;}
    sync(s,r,at);
    if(!r.valid()||!primary(s,r)||!isUid(uid)||excluded.contains(uid))return;
    auto it=talking.find(key);
    if(it!=talking.end() && it->person.uid==uid && it->room==r)return;
    stop(key,at);
    Total start{uid,nick};start.turns=1;
    store->add(r,at.wall.date(),start,at.wall);
    talking.insert(key,{r,{uid,nick},at});
}
QString safeName(QString name){
    return name.replace('[','(').replace(']',')').replace(QRegularExpression("[\\r\\n]")," ").left(48);
}
QString displayName(const Total& t,bool voice){
    return voice && t.uid==voiceBridge ? QStringLiteral("Discord voice bridge") : t.name;
}
QStringList rankingLines(const Room& r,const QString& period,bool vc){
    QStringList lines;
    auto list=store->rows(r,period,vc,{},vc?speakingLimit:textLimit);
    for(int i=0;i<list.size();++i){
        auto& t=list[i];
        lines<<QString("%1. %2 - %3").arg(i+1).arg(safeName(displayName(t,vc)),
             vc?activityDuration(t.ms):QString::number(t.messages)+(t.messages==1?" message":" messages"));
    }
    if(list.isEmpty())lines<<"No activity recorded.";
    return lines;
}
QString boardText(const Room& r,const QString& period,bool vc){
    QString heading=QString("%1 | %2 | %3").arg(vc?"Top speakers":"Top texters",safeName(r.name),period);
    if(auto roster=rosterFor(r))heading+=QString(" | %1 connected").arg(roster->names.size());
    return heading+'\n'+rankingLines(r,period,vc).join("\n");
}
QList<Total> liveConnected(const Room& room,const QString& period){
    QMap<QString,QString> live;
    for(const auto& visit:activeStays)if(visit.room==room)live.insert(visit.uid,visit.name);
    return store->connectedTotals(room,period,QDateTime::currentDateTime(),live);
}
QStringList connectedLines(const Room& room,const QString& period){
    QStringList lines;
    for(const auto& user:liveConnected(room,period).mid(0,connectedLimit))
        lines<<QString("%1. %2 - %3").arg(lines.size()+1).arg(safeName(user.name),activityDuration(user.ms));
    if(lines.isEmpty())lines<<"No connected users observed.";
    return lines;
}
QString channelLeaderboards(const Room& r,const QString& period){
    auto speakers=rankingLines(r,period,true),texters=rankingLines(r,period,false);
    auto connected=connectedLines(r,period);
    return "Leaderboards:\nTop Speakers:\n"+speakers.join("\n")+"\n\nTop Texters:\n"+texters.join("\n")
           +"\n\nLongest Connected (online):\n"+connected.join("\n");
}
bool command(const QString& text,QString& cmd,QString& period,bool& valid){
    auto parts=text.simplified().toLower().split(' ',Qt::SkipEmptyParts);
    if(parts.isEmpty())return false;
    cmd=parts.first();
    if(cmd=="!lb")cmd="!leaderboard";
    if(cmd!="!lbtime"&&cmd!="!lbconn"&&cmd!="!lbvc"&&cmd!="!lbtxt"&&cmd!="!leaderboard"&&cmd!="!stats")return false;
    period=parts.size()>1?canonicalPeriod(parts[1]):"7d";
    valid=parts.size()<=2 && rollingPeriods.contains(period);
    return true;
}
// TeamSpeak can echo a send through its text callback, including on another tab.
struct SentReply { uint64 server; Room room; int mode; anyID peer; QString sender; QByteArray bytes; qint64 until; };
QList<SentReply> sentReplies;
QMutex sentLock;
bool isReplyEcho(uint64 s,const Room& room,int mode,anyID peer,const QString& uid,const QByteArray& bytes){
    QMutexLocker lock(&sentLock);
    const auto time=now().tick;
    while(!sentReplies.isEmpty() && sentReplies.first().until<time)sentReplies.removeFirst();
    for(const auto& entry:sentReplies){
        if(entry.mode!=mode || entry.bytes!=bytes || entry.sender!=uid)continue;
        if(mode==TextMessageTarget_CHANNEL ? entry.room==room : entry.server==s && entry.peer==peer)return true;
    }
    return false;
}
bool closeOpenPrivateTab(uint64 server,const QString& uid,const QString& nick){
    if(api.getCurrentServerConnectionHandlerID()!=server)return false;
    QAbstractButton* match=nullptr;
    for(auto* widget:QApplication::allWidgets()){
        auto* tabs=qobject_cast<QTabWidget*>(widget);
        if(!tabs || !tabs->inherits("ChatTabWidget") || !tabs->isVisible())continue;
        auto* bar=tabs->findChild<QTabBar*>();
        if(!bar)continue;
        // The first two tabs are the server and channel conversations.
        for(int i=2;i<tabs->count();++i){
            if(tabs->tabText(i)!=nick)continue;
            auto* page=tabs->widget(i);
            bool linked=false;
            for(auto* view:page->findChildren<QTextEdit*>()){
                const auto* doc=view->document();
                for(auto block=doc->lastBlock();block.isValid() && !linked;block=block.previous()){
                    for(auto fragment=block.begin();!fragment.atEnd();++fragment){
                        const auto href=fragment.fragment().charFormat().anchorHref();
                        if(!href.startsWith("client://"))continue;
                        const auto link=QUrl::fromPercentEncoding(href.toUtf8());
                        if(link.section('/',3).section('~',0,0)==uid){linked=true;break;}
                    }
                }
                if(linked)break;
            }
            if(!linked)continue;
            for(auto side:{QTabBar::RightSide,QTabBar::LeftSide}){
                auto* button=qobject_cast<QAbstractButton*>(bar->tabButton(i,side));
                if(!button || button->objectName()!="ChatTabCloseButton")continue;
                if(match)return false;
                match=button;
            }
        }
    }
    if(!match)return false;
    match->click();
    return true;
}
using Conversation=QPair<uint64,QString>;
struct PendingClose {
    anyID client;
    QString nick;
    quint64 generation;
    QSet<QByteArray> receipts;
};
QMap<Conversation,PendingClose> pendingCloses;
QHash<QByteArray,Conversation> receiptOwners;
QByteArray pluginId;
quint64 nextGeneration=0;

void finishPrivateReply(const Conversation& key,quint64 generation){
    auto it=pendingCloses.find(key);
    if(it==pendingCloses.end() || it->generation!=generation)return;
    const auto pending=it.value();
    pendingCloses.erase(it);
    for(const auto& code:pending.receipts)receiptOwners.remove(code);
    if(clientField(key.first,pending.client,CLIENT_UNIQUE_IDENTIFIER)!=key.second)return;
    // The SDK notification tells the requester that the bridge ended the
    // conversation. A local widget click alone is not a delivery receipt.
    auto err=api.clientChatClosed(key.first,key.second.toUtf8(),pending.client,nullptr);
    if(err)logError(QString("Could not signal private chat closure (%1).").arg(err));
    closeOpenPrivateTab(key.first,key.second,pending.nick);
}
void scheduleClose(const Conversation& key,quint64 generation,int delay,bool fallback=false){
    if(!owner)return;
    QTimer::singleShot(delay,owner,[=]{
        auto it=pendingCloses.constFind(key);
        if(it!=pendingCloses.cend() && (fallback || it->receipts.isEmpty()))finishPrivateReply(key,generation);
    });
}
void receivedAck(uint64 server,const QByteArray& code,unsigned error){
    auto receipt=receiptOwners.find(code);
    if(receipt==receiptOwners.end() || receipt.value().first!=server)return;
    const Conversation key=receipt.value();
    receiptOwners.erase(receipt);
    auto it=pendingCloses.find(key);
    if(it==pendingCloses.end())return;
    it->receipts.remove(code);
    if(error)logError(QString("Private command reply rejected (%1).").arg(error));
    if(it->receipts.isEmpty())scheduleClose(key,it->generation,250);
}
bool reply(uint64 s,anyID id,const QString& uid,int mode,const Room& room,QString text){
    anyID me=0;
    if(api.getClientID(s,&me))return false;
    auto sender=clientField(s,me,CLIENT_UNIQUE_IDENTIFIER);
    QByteArray part;
    auto send=[&]{
        if(clientField(s,id,CLIENT_UNIQUE_IDENTIFIER)!=uid || !(location(s)==room))return false;
        {
            QMutexLocker lock(&sentLock);
            auto time=now().tick;
            while(!sentReplies.isEmpty() && sentReplies.first().until<time)sentReplies.removeFirst();
            sentReplies.append({s,room,mode,id,sender,part,time+10000});
        }
        QByteArray code;
        Conversation key{s,uid};
        if(mode==TextMessageTarget_CLIENT && !pluginId.isEmpty()){
            char buffer[128]{};
            api.createReturnCode(pluginId.constData(),buffer,sizeof(buffer));
            code=buffer;
            if(!code.isEmpty()){
                receiptOwners.insert(code,key);
                pendingCloses[key].receipts.insert(code);
            }
        }
        unsigned err=mode==TextMessageTarget_CHANNEL
            ?api.requestSendChannelTextMsg(s,part.constData(),room.channel.toULongLong(),nullptr)
            :api.requestSendPrivateTextMsg(s,part.constData(),id,code.isEmpty()?nullptr:code.constData());
        if(err && !code.isEmpty())receivedAck(s,code,err);
        if(err)logError(QString("Could not send command reply (TeamSpeak error %1).").arg(err));
        return err==0;
    };
    for(const auto& line:text.split('\n')){
        auto bytes=line.toUtf8();
        if(!part.isEmpty() && part.size()+1+bytes.size()>900){
            if(!send())return false;
            part.clear();
        }
        if(!part.isEmpty())part+='\n';
        part+=bytes;
    }
    return !part.isEmpty() && send();
}
void reportCommand(uint64 server,anyID client,const QString& uid,const Room& room,const QStringList& parts,Moment at){
    if(!primary(server,room) || !(location(server)==room))return;
    const auto key=qMakePair(room.server,room.channel);
    const auto time=at.tick;
    if(time<nextReport.value(key) || time<webhookRetryAt)return;
    auto feedback=[&](const QString& text){reply(server,client,uid,TextMessageTarget_CHANNEL,room,text);};
    if(!validDiscordWebhook(webhook)){
        nextReport[key]=time+10000;
        feedback("Activity reports need a Discord webhook in Activity Tracking settings.");return;
    }
    static const QHash<QString,QString> aliases{{"1d","24h"},{"24hr","24h"},{"1w","7d"},{"1m","30d"},{"3m","90d"},{"6m","180d"},{"1y","360d"}};
    const auto argument=parts.value(1,"7d").toLower();
    const auto period=canonicalPeriod(aliases.value(argument,argument));
    if(parts.size()>2 || !rollingPeriods.contains(period)){
        feedback("Use !activity with 1d, 1w, 1m, 3m, 6m, 1y or all.");return;
    }
    nextReport[key]=time+60000;
    for(auto it=talking.begin();it!=talking.end();++it)if(it->room==room)checkpoint(it.value(),at);
    const auto* roster=rosterFor(room);
    ChartData chart{room,period,store->rows(room,period,true,{},speakingLimit,at.wall),
        store->rows(room,period,false,{},textLimit,at.wall),store->occupancy(room,period,at.wall),
        roster?roster->names.size():-1,liveConnected(room,period).mid(0,connectedLimit)};
    for(auto& speaker:chart.voice)speaker.name=displayName(speaker,true);
    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);
    if(!activityCharts(chart,true,true,true,true).save(&buffer,"PNG")){
        feedback("Activity Tracking could not create the report image.");return;
    }
    auto* upload=postReport(*network,webhook,period,png);
    QObject::connect(upload,&QNetworkReply::finished,owner,[upload,server,client,uid,room]{
        const auto status=upload->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(upload->error()!=QNetworkReply::NoError || status<200 || status>=300){
            if(status==429){
                const auto body=QJsonDocument::fromJson(upload->readAll()).object();
                const double seconds=body.value("retry_after").toDouble(60);
                webhookRetryAt=now().tick+qint64(qBound(1.0,seconds,86400.0)*1000);
            }
            QString error=status?QString("Activity report upload failed (HTTP %1).").arg(status):
                QString("Activity report upload failed (network error %1).").arg(int(upload->error()));
            logError(error);
            if(location(server)==room)reply(server,client,uid,TextMessageTarget_CHANNEL,room,error);
        }
        upload->deleteLater();
    });
}
void message(uint64 s,anyID id,int mode,const QString& uid,const QString& nick,const QString& text,const Room& r,Moment at){
    if(!r.valid()||!isUid(uid))return;
    sync(s,r,at);
    QString cmd,period;bool valid=false;
    const auto parts=text.simplified().split(' ',Qt::SkipEmptyParts);
    if(parts.value(0).compare("!activity",Qt::CaseInsensitive)==0){
        if(mode==TextMessageTarget_CHANNEL)reportCommand(s,id,uid,r,parts,at);
        return;
    }
    if(command(text,cmd,period,valid)){
        const bool channel=mode==TextMessageTarget_CHANNEL;
        if((channel && (!admins.contains(uid) || !primary(s,r))) || !(location(s)==r))return;
        QStringList output;
        if(!valid)output<<"Use !lbvc, !lbtxt, !lbconn, !lbtime, !lb (or !leaderboard), or !stats with 24h, 7d, 30d, 90d, 180d, 360d or all.";
        else{
            for(auto it=talking.begin();it!=talking.end();++it)if(it->room==r)checkpoint(it.value(),at);
            if(cmd=="!lbtime"){
                output<<"Longest connected (online) | "+safeName(r.name)+" | "+period+"\n"+connectedLines(r,period).join("\n");
            }else if(cmd=="!lbconn"){
                QStringList lines{QString("Longest connected | %1 | %2").arg(safeName(r.name),period)};
                const auto users=store->longest(r,period,at.wall).mid(0,connectedLimit);
                for(const auto& t:users)lines<<QString("%1. %2 - %3").arg(lines.size()).arg(safeName(t.name),activityDuration(t.ms));
                if(users.isEmpty())lines<<"No stays observed.";
                output<<lines.join("\n");
            }else if(cmd=="!stats"){
                auto list=store->rows(r,period,true,uid,1);auto t=list.value(0);
                output<<QString("%1 | %2 | %3: %4, %5 speaking turns, %6 messages, %7 words")
                      .arg(safeName(t.name.isEmpty()?nick:t.name),safeName(r.name),period,activityDuration(t.ms)).arg(t.turns).arg(t.messages).arg(t.words);
            }else{
                if(channel && cmd=="!leaderboard")output<<channelLeaderboards(r,period);
                else{
                    if(cmd!="!lbtxt")output<<boardText(r,period,true);
                    if(cmd!="!lbvc"){
                        auto textBoard=boardText(r,period,false);
                        if(cmd=="!leaderboard")textBoard+="\n\nLongest Connected (online):\n"+connectedLines(r,period).join("\n");
                        output<<textBoard;
                    }
                }
            }
        }
        const Conversation key{s,uid};
        if(!channel){
            // Overlapping commands share outstanding receipts. Older timers
            // cannot close a newer exchange with the same user.
            auto& close=pendingCloses[key];
            close.client=id;
            close.nick=nick;
            close.generation=++nextGeneration;
        }
        for(const auto& answer:output)if(!reply(s,id,uid,mode,r,answer))break;
        if(!channel){
            const auto& close=pendingCloses[key];
            scheduleClose(key,close.generation,close.receipts.isEmpty()?350:5000,true);
        }
        return;
    }
    if(mode!=TextMessageTarget_CHANNEL || !primary(s,r))return;
    Total t{uid,nick};
    QString body=text;
    if(uid==textBridge){
        // The deployed relay's normal Telegram plate is blue even without TG-.
        static const QRegularExpression styled(
            R"(^\s*\[B\]\[COLOR=(#[0-9a-f]{6})\]\[([^\r\n]+?)\]\[/COLOR\]\[/B\]\s*:?\s*)",
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression plain(R"(^\s*\[([^\[\]\r\n]+)\]\s*:?\s*)");
        auto m=styled.match(text);
        QString sender;
        bool telegram=false;
        if(m.hasMatch()){
            sender=m.captured(2).trimmed();
            telegram=m.captured(1).compare("#0088cc",Qt::CaseInsensitive)==0;
        }else{
            m=plain.match(text);
            if(m.hasMatch())sender=m.captured(1).trimmed();
        }
        if(sender.startsWith("TG-",Qt::CaseInsensitive)){
            telegram=true;
            sender=sender.mid(3).trimmed();
        }
        if(m.hasMatch()){
            body=text.mid(m.capturedEnd());
            if(command(body,cmd,period,valid))return;
        }
        if(!sender.isEmpty()){
            const QString platform=telegram?"Telegram":"Discord";
            t.uid="relay:"+platform.toLower()+":"+sender.normalized(QString::NormalizationForm_C).toCaseFolded();
            t.name=sender+" ("+platform+")";
        }else{
            t.uid="relay:unclassified";
            t.name="Text bridge (unclassified)";
        }
    }else if(excluded.contains(uid))return;
    t.messages=1;t.words=wordCount(body);
    store->add(r,at.wall.date(),t,at.wall);
}
QStringList sorted(const QSet<QString>& ids){auto list=ids.values();list.sort();return list;}
QSet<QString> uidList(QString text) {
    QSet<QString> out;
    for(auto& id:text.split(QRegularExpression("\\s+"),Qt::SkipEmptyParts)){
        if(!isUid(id))throw std::runtime_error("Enter one valid TeamSpeak unique ID per line.");
        out.insert(id);
    }
    return out;
}
bool individual(const QString& uid){
    return (isUid(uid) && uid!=textBridge && uid!=voiceBridge) ||
        uid.startsWith("relay:telegram:") || uid.startsWith("relay:discord:");
}
QString chatAccount(const QTextBlock& block){
    // Only accept the actual sender anchor before the message, never client links in its body.
    for(auto it=block.begin();!it.atEnd();++it){
        auto f=it.fragment();
        auto href=QUrl::fromPercentEncoding(f.charFormat().anchorHref().toUtf8());
        if(!href.startsWith("client://"))continue;
        const int offset=f.position()-block.position();
        static const QRegularExpression prefix(R"(^[\s\x{fffc}]*(?:<\d{2}:\d{2}:\d{2}>\s*)?$)");
        if(!prefix.match(block.text().left(offset)).hasMatch() || href.section('/',3).section('~',0,0)!=textBridge)return {};
        auto body=block.text().mid(offset+f.length());
        static const QRegularExpression plate(R"(^\s*:\s*\[([^\[\]\r\n]+)\])");
        auto found=plate.match(body);
        if(!found.hasMatch())return {};
        QString name=found.captured(1).trimmed();
        QTextCursor cursor(block);cursor.setPosition(f.position()+f.length()+found.capturedStart(1));
        cursor.movePosition(QTextCursor::NextCharacter,QTextCursor::KeepAnchor);
        bool tg=cursor.charFormat().foreground().color()==QColor("#0088cc");
        if(name.startsWith("TG-",Qt::CaseInsensitive)){tg=true;name=name.mid(3).trimmed();}
        if(name.isEmpty())return {};
        return (tg?QString("relay:telegram:"):QString("relay:discord:"))+name.normalized(QString::NormalizationForm_C).toCaseFolded();
    }
    return {};
}
class Dashboard final : public QDialog {
    QComboBox *roomBox=new QComboBox,*periodBox=new QComboBox,*metric=new QComboBox;
    QTableWidget* table=new QTableWidget;
    QPlainTextEdit *allowed=new QPlainTextEdit,*ignored=new QPlainTextEdit;
    QLineEdit *textId=new QLineEdit,*voiceId=new QLineEdit;
    QPushButton* removeText=new QPushButton("Delete text row");
    QPushButton* importHistory=new QPushButton("Import history");
    QLabel* summary=new QLabel;
    QList<Room> list;
    QLabel* preview=new QLabel;
    QScrollArea* previewArea=new QScrollArea;
    QCheckBox *exportVoice=new QCheckBox("Voice"),*exportText=new QCheckBox("Text"),*exportConnections=new QCheckBox("Connections");
    QPushButton* copy=new QPushButton("Copy chart image");
    Room importRoom;
    QJsonObject pendingHistory;
    QComboBox* userOrder=new QComboBox;
    ChartData chart;
    void drawPreview(){
        auto img=activityCharts(chart,metric->currentIndex()==0,metric->currentIndex()==1,metric->currentIndex()==2,metric->currentIndex()==4);
        int w=qBound(300,width()-70,900);
        preview->setPixmap(QPixmap::fromImage(img.scaledToWidth(w,Qt::SmoothTransformation)));
    }
    void refresh(){
        auto current=roomBox->currentIndex();
        Room chosen=list.value(current);
        if(!chosen.valid())chosen=rooms.value(api.getCurrentServerConnectionHandlerID());
        list=store->rooms();
        {
            QSignalBlocker block(roomBox);roomBox->clear();int selected=0;
            for(int i=0;i<list.size();++i){
                auto r=list[i];roomBox->addItem(QString("%1  |  #%2").arg(r.name,r.channel));
                roomBox->setItemData(i,r.server,Qt::ToolTipRole);
                if(r==chosen)selected=i;
            }
            if(!list.isEmpty())roomBox->setCurrentIndex(selected);
        }
        auto r=list.value(roomBox->currentIndex());
        const QString period=periodBox->currentText();
        auto roster=rosterFor(r);
        chart={r,period,{}, {}, {},roster?roster->names.size():-1};
        bool voice=metric->currentIndex()==0, connections=metric->currentIndex()==2, stays=metric->currentIndex()==3, liveTime=metric->currentIndex()==4;
        QList<Total> rows;
        if(r.valid()){
            auto online=liveConnected(r,period);chart.online=online.mid(0,connectedLimit);
            if(liveTime)rows=online;
            else if(stays)rows=store->longest(r,period,QDateTime::currentDateTime());
            else if(!connections)rows=store->rows(r,period,voice,{},-1);
            chart.voice=voice?rows.mid(0,speakingLimit):store->rows(r,period,true,{},speakingLimit);
            for(auto& t:chart.voice)t.name=displayName(t,true);
            chart.text=metric->currentIndex()==1?rows.mid(0,textLimit):store->rows(r,period,false,{},textLimit);
            chart.connections=store->occupancy(r,period,QDateTime::currentDateTime());
        }
        if(userOrder->currentIndex()!=2){
            bool descending=userOrder->currentIndex()==1;
            std::stable_sort(rows.begin(),rows.end(),[voice,descending](const Total& a,const Total& b){
                int order=QString::compare(displayName(a,voice),displayName(b,voice),Qt::CaseInsensitive);
                if(!order)order=QString::compare(a.uid,b.uid);
                return descending?order>0:order<0;
            });
        }
        if(userOrder->currentIndex()==2)rows=rows.mid(0,voice?speakingLimit:metric->currentIndex()==1?textLimit:connectedLimit);
        QString selected;
        if(auto* item=table->item(table->currentRow(),0))selected=item->data(Qt::UserRole).toString();
        table->setCurrentItem(nullptr);
        table->setColumnCount(connections?1:stays?3:2);
        if(connections){
            table->setHorizontalHeaderLabels({"Currently connected"});
            table->setRowCount(roster?roster->names.size():0);
            if(roster)for(int i=0;i<roster->names.size();++i)table->setItem(i,0,new QTableWidgetItem(roster->names[userOrder->currentIndex()==1?roster->names.size()-1-i:i]));
        }else{
            QStringList headers{"User",liveTime?"Total connected time":stays?"Longest stay":voice?"Total speaking time":"Messages"};
            if(stays)headers<<"Observed stays";
            table->setHorizontalHeaderLabels(headers);
            table->setRowCount(rows.size());
            for(int i=0;i<rows.size();++i){
                const auto& t=rows[i];
                auto* n=new QTableWidgetItem(displayName(t,voice));n->setToolTip(t.uid);
                n->setData(Qt::UserRole,t.uid);table->setItem(i,0,n);
                if(t.uid==selected)table->selectRow(i);
                table->setItem(i,1,new QTableWidgetItem((stays||voice||liveTime)?activityDuration(t.ms):QString::number(t.messages)));
                if(stays)table->setItem(i,2,new QTableWidgetItem(QString::number(t.turns)));
            }
        }
        removeText->setVisible(metric->currentIndex()==1);
        importHistory->setEnabled(r.valid());
        previewArea->setVisible(!stays);
        if(!stays)drawPreview();
        copy->setEnabled(r.valid()&&(exportVoice->isChecked()||exportText->isChecked()||exportConnections->isChecked()));
        summary->setText(roster?QString("%1 connected now").arg(roster->names.size()):r.valid()?"Live headcount unavailable":"Join a channel to begin tracking.");
    }
    void copyImage(){
        refresh();
        auto img=activityCharts(chart,exportVoice->isChecked(),exportText->isChecked(),exportConnections->isChecked(),exportConnections->isChecked());
        if(!chart.room.valid()||img.isNull())return;
        QApplication::clipboard()->setImage(img);
        summary->setText("Chart image copied. Paste it into chat.");
    }
public:
    void chooseLink(const Room& room,const QString& source){
        auto names=store->accounts(room.server);
        if(!individual(source) || !names.contains(source))return;
        auto* dialog=new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle("Link activity accounts");
        auto* layout=new QVBoxLayout(dialog);
        auto* label=new QLabel(dialog);label->setTextFormat(Qt::PlainText);
        label->setText("Combine "+names.value(source)+" with:");layout->addWidget(label);
        auto* choices=new QComboBox(dialog);
        auto sourceMain=store->mainAccount(room.server,source);
        auto ids=names.keys();
        auto labelFor=[&names](const QString& uid){return names.value(uid)+(isUid(uid)?" (TeamSpeak)":"");};
        std::stable_sort(ids.begin(),ids.end(),[&labelFor](const QString& a,const QString& b){
            return QString::compare(labelFor(a),labelFor(b),Qt::CaseInsensitive)<0;
        });
        for(const auto& uid:ids){
            if(uid==sourceMain || !individual(uid) || store->mainAccount(room.server,uid)!=uid)continue;
            choices->addItem(labelFor(uid)+"  -  "+uid,uid);
        }
        choices->setCurrentIndex(choices->count()?0:-1);
        layout->addWidget(choices);
        layout->addWidget(new QLabel("The selected account supplies the leaderboard name. A linked TeamSpeak account takes priority."));
        auto* actions=new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto* link=actions->addButton("Link accounts",QDialogButtonBox::AcceptRole);
        link->setEnabled(choices->count()>0);layout->addWidget(actions);
        connect(actions,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
        connect(link,&QPushButton::clicked,dialog,[=]{
            try{store->linkAccounts(room.server,source,choices->currentData().toString());refresh();dialog->accept();}
            catch(const std::exception& e){label->setText(QString::fromUtf8(e.what()));}
        });
        dialog->show();
    }
    Dashboard(){
        setAttribute(Qt::WA_DeleteOnClose);setWindowTitle("Activity Tracking");resize(860,730);
        auto* root=new QVBoxLayout(this);auto* tabs=new QTabWidget;root->addWidget(tabs);
        auto* page=new QWidget;auto* layout=new QVBoxLayout(page);tabs->addTab(page,"Leaderboards");
        auto* filters=new QHBoxLayout;filters->addWidget(roomBox,1);filters->addWidget(metric);filters->addWidget(periodBox);layout->addLayout(filters);
        userOrder->addItems({"User A-Z","User Z-A","Activity rank"});
        filters->addWidget(userOrder);
        metric->addItems({"Voice","Text","Connections","Longest connected","Connected time (online)"});periodBox->addItems(rollingPeriods);periodBox->setCurrentText("7d");
        table->setColumnCount(3);table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        table->horizontalHeader()->setStyleSheet("QHeaderView::section { color:#F2F3F5; background:#2B2D31; padding:5px; border:1px solid #4E5058; }");
        layout->addWidget(summary);
        auto* scroll=previewArea;scroll->setWidgetResizable(true);scroll->setWidget(preview);
        preview->setAlignment(Qt::AlignCenter);layout->addWidget(scroll,2);layout->addWidget(table,1);
        auto* exportRow=new QHBoxLayout;exportRow->addWidget(new QLabel("Include in image"));
        for(auto* box:{exportVoice,exportText,exportConnections}){
            box->setChecked(true);exportRow->addWidget(box);
            connect(box,&QCheckBox::toggled,this,[this]{copy->setEnabled(chart.room.valid()&&(exportVoice->isChecked()||exportText->isChecked()||exportConnections->isChecked()));});
        }
        exportRow->addStretch();exportRow->addWidget(copy);layout->addLayout(exportRow);
        auto* historyRow=new QHBoxLayout;
        historyRow->addWidget(importHistory);historyRow->addWidget(removeText);historyRow->addStretch();
        layout->addLayout(historyRow);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(table,&QTableWidget::customContextMenuRequested,this,[this](QPoint pos){
            if(metric->currentIndex()==2)return;
            auto* item=table->itemAt(pos);if(!item)return;
            auto uid=table->item(item->row(),0)->data(Qt::UserRole).toString();
            if(!individual(uid))return;
            auto room=chart.room;
            auto* menu=new QMenu(table);menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addAction("Link activity account",this,[=]{guarded([&]{chooseLink(room,uid);});});
            menu->popup(table->viewport()->mapToGlobal(pos));
        });
        connect(removeText,&QPushButton::clicked,this,[this]{
            auto* item=table->item(table->currentRow(),0);
            if(!item || metric->currentIndex()!=1){summary->setText("Select a text row first.");return;}
            const QString uid=item->data(Qt::UserRole).toString(),period=periodBox->currentText();
            const Room room=chart.room;
            if(QMessageBox::question(this,"Delete text row",QString("Delete %1's message and word totals in %2 for the selected period (%3)?").arg(item->text(),room.name,period),QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
            try{store->deleteText(room,uid,period);refresh();}
            catch(const std::exception& e){QMessageBox::warning(this,"Delete text row",e.what());}
        });
        auto* historyPane=new QWidget(page);
        auto* historyLayout=new QVBoxLayout(historyPane);
        auto* path=new QLineEdit;
        path->setPlaceholderText("Paste the path to your history JSON file");
        auto* status=new QLabel;
        status->setTextFormat(Qt::PlainText);status->setWordWrap(true);
        auto* actions=new QHBoxLayout;
        auto* previewHistory=new QPushButton("Preview history");
        auto* apply=new QPushButton("Apply import");
        auto* cancel=new QPushButton("Close");
        actions->addWidget(previewHistory);actions->addWidget(apply);actions->addWidget(cancel);
        historyLayout->addWidget(path);historyLayout->addWidget(status);historyLayout->addLayout(actions);
        layout->addWidget(historyPane);historyPane->hide();
        connect(cancel,&QPushButton::clicked,historyPane,&QWidget::hide);
        connect(importHistory,&QPushButton::clicked,this,[=]{
            importRoom=chart.room;pendingHistory={};apply->setEnabled(false);
            status->setText(QString("Import into %1 (#%2)").arg(importRoom.name,importRoom.channel));
            historyPane->show();path->setFocus();path->selectAll();
        });
        connect(path,&QLineEdit::textChanged,this,[=]{pendingHistory={};apply->setEnabled(false);status->clear();});
        connect(previewHistory,&QPushButton::clicked,this,[=]{
            pendingHistory={};apply->setEnabled(false);
            auto filename=path->text().trimmed();
            if(filename.startsWith('"') && filename.endsWith('"'))filename=filename.mid(1,filename.size()-2);
            if(filename.startsWith("file:",Qt::CaseInsensitive))filename=QUrl(filename).toLocalFile();
            QFile file(filename);
            if(!file.open(QIODevice::ReadOnly) || file.size()>32*1024*1024){
                status->setText("Could not read that file (32 MB maximum).");return;
            }
            auto packet=QJsonDocument::fromJson(file.readAll()).object();
            if(packet["format"]!="xa-activity-text-v1" || packet["rows"].toArray().isEmpty()){
                status->setText("Unrecognized or empty activity history file.");return;
            }
            status->setText(QString("Apply to %1 (#%2) to replace %3 daily text totals, %4 through %5.")
                .arg(importRoom.name,importRoom.channel).arg(packet["rows"].toArray().size())
                .arg(packet["start"].toString(),packet["end"].toString()));
            pendingHistory=packet;apply->setEnabled(true);
        });
        connect(roomBox,QOverload<int>::of(&QComboBox::currentIndexChanged),historyPane,&QWidget::hide);
        connect(apply,&QPushButton::clicked,this,[=]{
            if(pendingHistory.isEmpty() || !(chart.room==importRoom))return;
            try{
                store->importText(importRoom,pendingHistory);
                const int count=pendingHistory["rows"].toArray().size();
                pendingHistory={};apply->setEnabled(false);metric->setCurrentText("Text");refresh();
                status->setText(QString("Imported %1 daily totals into %2.").arg(count).arg(importRoom.name));
            }catch(const std::exception& e){status->setText(QString::fromUtf8(e.what()));}
        });
        auto* config=new QWidget;auto* form=new QVBoxLayout(config);tabs->addTab(config,"Settings");
        auto* limits=new QHBoxLayout;
        auto addLimit=[limits](const QString& label,int value){
            auto* caption=new QLabel(label);
            auto* box=new QComboBox;
            box->setAccessibleName(label);
            box->addItem("Top 10",10);box->addItem("Top 20",20);
            box->setCurrentIndex(box->findData(value));
            limits->addWidget(caption);limits->addWidget(box);
            return box;
        };
        auto* speakingBox=addLimit("Speaking",speakingLimit);
        auto* textBox=addLimit("Text",textLimit);
        auto* connectedBox=addLimit("Longest connected",connectedLimit);
        form->addLayout(limits);
        form->addWidget(new QLabel("Discord webhook URL for public !activity channel reports"));
        auto* webhookBox=new QLineEdit(webhook.toString());
        webhookBox->setEchoMode(QLineEdit::Password);webhookBox->setPlaceholderText("Paste a Discord webhook URL");
        form->addWidget(webhookBox);
        form->addWidget(new QLabel("Admins allowed to run commands in channel chat (one TeamSpeak UUID per line)"));
        allowed->setPlainText(sorted(admins).join("\n"));form->addWidget(allowed);
        form->addWidget(new QLabel("Text bridge UUID (track relayed usernames by platform)"));
        textId->setText(textBridge);form->addWidget(textId);
        form->addWidget(new QLabel("Voice bridge UUID (label its speaking time as Discord voice bridge)"));
        voiceId->setText(voiceBridge);form->addWidget(voiceId);
        form->addWidget(new QLabel("Exclude other identities from future rankings (one UUID per line)"));
        ignored->setPlainText(sorted(excluded).join("\n"));form->addWidget(ignored);
        auto* help=new QLabel("Everyone can PM the bridge. Listed admins can also use channel chat: !lbvc, !lbtxt, !lbconn, !lbtime, !lb (or !leaderboard), or !stats. Add 24h, 7d, 30d, 90d, 180d, 360d or all. Default: 7d.");
        help->setWordWrap(true);form->addWidget(help);
        auto* save=new QPushButton("Save settings");form->addWidget(save);
        auto* saveStatus=new QLabel;saveStatus->setTextFormat(Qt::PlainText);form->addWidget(saveStatus);
        connect(save,&QPushButton::clicked,this,[this,speakingBox,textBox,connectedBox,webhookBox,saveStatus]{
            try {
                auto a=uidList(allowed->toPlainText()),e=uidList(ignored->toPlainText());
                auto t=textId->text().trimmed(),v=voiceId->text().trimmed();
                if((!t.isEmpty()&&!isUid(t))||(!v.isEmpty()&&!isUid(v)))
                    throw std::runtime_error("Bridge fields take one TeamSpeak unique ID each.");
                QSettings cfg(settingsPath,QSettings::IniFormat);
                const auto rawUrl=webhookBox->text().trimmed();
                const QUrl url(rawUrl,QUrl::StrictMode);
                if(!rawUrl.isEmpty() && !validDiscordWebhook(url))throw std::runtime_error("Enter a Discord HTTPS webhook URL or leave it empty.");
                cfg.setValue("discordWebhookProtected",webhookSecret(url.toEncoded(),true).toBase64());
                cfg.setValue("speakingLimit",speakingBox->currentData());
                cfg.setValue("textLimit",textBox->currentData());
                cfg.setValue("connectedLimit",connectedBox->currentData());
                cfg.setValue("textBridge",t);cfg.setValue("voiceBridge",v);
                cfg.setValue("admins",sorted(a));cfg.setValue("exclude",sorted(e));cfg.sync();
                if(cfg.status()!=QSettings::NoError)throw std::runtime_error("Could not save settings.");
                speakingLimit=speakingBox->currentData().toInt();textLimit=textBox->currentData().toInt();connectedLimit=connectedBox->currentData().toInt();
                webhook=url;refresh();
                admins=a;excluded=e;textBridge=t;voiceBridge=v;
                auto at=now();for(auto key:talking.keys())if(e.contains(talking[key].person.uid))stop(key,at);
                saveStatus->setText("Settings saved.");
            } catch(const std::exception& e){saveStatus->setText(QString::fromUtf8(e.what()));}
        });
        connect(metric,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this](int index){
            if(index==4){QSignalBlocker block(userOrder);userOrder->setCurrentIndex(2);}
        });
        for(auto* box:{roomBox,metric,periodBox,userOrder})connect(box,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{guarded([this]{refresh();});});
        connect(copy,&QPushButton::clicked,this,[this]{guarded([this]{copyImage();});});
        auto* timer=new QTimer(this);connect(timer,&QTimer::timeout,this,[this]{guarded([this]{refresh();});});timer->start(5000);refresh();
    }
};
void show(){
    if(!panel)panel=new Dashboard;
    panel->show();panel->raise();panel->activateWindow();
}
class ChatLinkFilter final : public QObject {
    bool eventFilter(QObject* object,QEvent* event) override {
        if(event->type()!=QEvent::ContextMenu || textBridge.isEmpty())return false;
        auto* view=qobject_cast<QTextEdit*>(object->parent());
        if(!view || object!=view->viewport() || !(view->inherits("ChatTab") || view->objectName()=="ChatTab"))return false;
        QTabWidget* tabs=nullptr;
        for(auto* parent=view->parentWidget();parent;parent=parent->parentWidget()){
            if(parent->inherits("ChatTabWidget")){tabs=qobject_cast<QTabWidget*>(parent);break;}
        }
        if(!tabs || tabs->currentIndex()!=1 || !view->isVisible())return false;
        auto* context=static_cast<QContextMenuEvent*>(event);
        auto uid=chatAccount(view->cursorForPosition(context->pos()).block());
        auto room=rooms.value(api.getCurrentServerConnectionHandlerID());
        if(uid.isEmpty() || !room.valid())return false;
        auto* menu=view->createStandardContextMenu(context->pos());
        menu->setAttribute(Qt::WA_DeleteOnClose);menu->addSeparator();
        menu->addAction("Link activity account",this,[room,uid]{
            guarded([&]{show();static_cast<Dashboard*>(panel.data())->chooseLink(room,uid);});
        });
        menu->popup(context->globalPos());return true;
    }
};
void moved(uint64 s,anyID id,uint64 old,uint64 next){
    if(old==next)return;
    auto at=now();anyID me=0;bool self=!api.getClientID(s,&me)&&me==id;
    auto r=self?location(s):Room{};
    const auto uid=next?clientField(s,id,CLIENT_UNIQUE_IDENTIFIER):QString();
    const auto name=next?clientField(s,id,CLIENT_NICKNAME):QString();
    int kind=0;const bool regular=next && !api.getClientVariableAsInt(s,id,CLIENT_TYPE,&kind) && kind==0;
    post([=]{
        if(self){stopTab(s,at);sync(s,r,at);}else stop({s,id},at);
        const Speaker key{s,id};
        const auto room=rooms.value(s);
        if(activeStays.contains(key) && activeStays.value(key).room.channel==QString::number(old))finishStay(key,at);
        if(regular && room.valid() && primary(s,room) && room.channel==QString::number(next) && isUid(uid) && !excluded.contains(uid) && !activeStays.contains(key)){
            auto stamp=at.wall.toMSecsSinceEpoch();
            Stay visit{QUuid::createUuid().toString(QUuid::Id128),uid,name,room,stamp,stamp};
            store->saveStays({visit});activeStays.insert(key,visit);
        }
    });
}
}
EXPORT const char* ts3plugin_name(){return "Activity Tracking";}
EXPORT const char* ts3plugin_author(){return "XA";}
EXPORT const char* ts3plugin_version(){return "1.11.0";}
EXPORT const char* ts3plugin_description(){return "Channel voice and text leaderboards, channel admin commands, private commands, and clipboard images.";}
EXPORT int ts3plugin_apiVersion(){return 26;}
EXPORT void ts3plugin_setFunctionPointers(TS3Functions f){api=f;}
EXPORT void ts3plugin_registerPluginID(const char* id){pluginId=id;}
EXPORT int ts3plugin_onServerErrorEvent(uint64 s,const char*,unsigned int error,const char* rc,const char*){
    if(rc && *rc){QByteArray code(rc);post([=]{receivedAck(s,code,error);});}
    return 0;
}
EXPORT int ts3plugin_init(){
    if(!qApp||QThread::currentThread()!=qApp->thread())return 1;
    try{
        char path[4096]{};api.getConfigPath(path,sizeof(path));
        auto folder=QDir(QString::fromUtf8(path)).filePath("activity_tracking");
        if(!QDir().mkpath(folder))throw std::runtime_error("Could not create activity data folder");
        settingsPath=folder+"/settings.ini";QSettings cfg(settingsPath,QSettings::IniFormat);
        speakingLimit=readLimit(cfg,"speakingLimit",10);textLimit=readLimit(cfg,"textLimit",10);
        connectedLimit=readLimit(cfg,"connectedLimit",20);
        textBridge=cfg.value("textBridge").toString();voiceBridge=cfg.value("voiceBridge").toString();
        admins=uidList(cfg.value("admins").toStringList().join("\n"));excluded=uidList(cfg.value("exclude").toStringList().join("\n"));
        try{
            webhook=QUrl::fromEncoded(webhookSecret(QByteArray::fromBase64(cfg.value("discordWebhookProtected").toByteArray()),false));
        }catch(const std::exception& e){webhook.clear();logError(QString::fromUtf8(e.what()));}
        store=std::make_unique<Store>();store->open(folder+"/activity.sqlite");
        {QMutexLocker lock(&gate);owner=new ChatLinkFilter;qApp->installEventFilter(owner);}
        network=new QNetworkAccessManager(owner);
        auto* timer=new QTimer(owner);QObject::connect(timer,&QTimer::timeout,owner,[]{guarded(tick);});timer->start(5000);
        guarded(tick);return 0;
    }catch(const std::exception& e){logError(QString::fromUtf8(e.what()));store.reset();return 1;}
}
EXPORT void ts3plugin_shutdown(){
    QObject* old;{QMutexLocker lock(&gate);old=owner;owner=nullptr;}
    if(old)QCoreApplication::sendPostedEvents(old,QEvent::MetaCall);
    if(network)for(auto* upload:network->findChildren<QNetworkReply*>())QObject::disconnect(upload,nullptr,old,nullptr);
    delete old;network=nullptr;webhook.clear();nextReport.clear();webhookRetryAt=0;delete panel.data();auto at=now();
    for(auto key:talking.keys())guarded([&]{stop(key,at);});
    for(auto key:activeStays.keys())guarded([&]{finishStay(key,at);});
    activeStays.clear();talking.clear();rooms.clear();rosters.clear();pendingCloses.clear();receiptOwners.clear();store.reset();
    QMutexLocker lock(&sentLock);sentReplies.clear();
}
EXPORT int ts3plugin_offersConfigure(){return PLUGIN_OFFERS_CONFIGURE_QT_THREAD;}
EXPORT void ts3plugin_configure(void*,void*){post(show);}
EXPORT void ts3plugin_initMenus(PluginMenuItem*** items,char** icon){
    *icon=nullptr;*items=static_cast<PluginMenuItem**>(calloc(2,sizeof(PluginMenuItem*)));
    if(!*items)return;
    auto* m=static_cast<PluginMenuItem*>(calloc(1,sizeof(PluginMenuItem)));
    if(!m)return;
    m->type=PLUGIN_MENU_TYPE_GLOBAL;m->id=1;strcpy_s(m->text,"Activity Leaderboards");(*items)[0]=m;
}
EXPORT void ts3plugin_freeMemory(void* p){free(p);}
EXPORT void ts3plugin_onMenuItemEvent(uint64,PluginMenuType type,int item,uint64){if(type==PLUGIN_MENU_TYPE_GLOBAL&&item==1)post(show);}
EXPORT void ts3plugin_onConnectStatusChangeEvent(uint64 s,int status,unsigned int){
    auto at=now();
    if(status==STATUS_DISCONNECTED)post([=]{sync(s,{},at);});
    else if(status==STATUS_CONNECTION_ESTABLISHED){auto r=location(s);post([=]{sync(s,r,at);});}
}
EXPORT void ts3plugin_onTalkStatusChangeEvent(uint64 s,int status,int whisper,anyID id){
    auto at=now();
    if(status!=STATUS_TALKING||whisper){post([=]{stop({s,id},at);});return;}
    auto r=location(s);uint64 ch=0;
    if(!r.valid()||api.getChannelOfClient(s,id,&ch)||QString::number(ch)!=r.channel)return;
    auto uid=clientField(s,id,CLIENT_UNIQUE_IDENTIFIER),nick=clientField(s,id,CLIENT_NICKNAME);
    post([=]{voice(s,id,status,false,at,r,uid,nick);});
}
EXPORT int ts3plugin_onTextMessageEvent(uint64 s,anyID mode,anyID to,anyID from,const char* name,const char* uid,const char* msg,int ignored){
    if(ignored||!msg||(mode!=TextMessageTarget_CHANNEL && mode!=TextMessageTarget_CLIENT))return 0;
    anyID me=0;if(api.getClientID(s,&me))return 0;
    auto r=location(s);auto at=now();auto sender=QString::fromUtf8(uid),nick=QString::fromUtf8(name);
    if(from==me && !isUid(sender))sender=clientField(s,me,CLIENT_UNIQUE_IDENTIFIER);
    if(isReplyEcho(s,r,mode,to,sender,QByteArray(msg)))return mode==TextMessageTarget_CLIENT ? 1 : 0;
    if(mode==TextMessageTarget_CLIENT && (from==me||to!=me))return 0;
    auto text=QString::fromUtf8(msg);
    if(from==me && nick.isEmpty())nick=clientField(s,me,CLIENT_NICKNAME);
    if(mode==TextMessageTarget_CLIENT){
        QString cmd,period;bool valid=false;
        if(!r.valid() || !isUid(sender) || !command(text,cmd,period,valid))return 0;
    }
    post([=]{message(s,from,mode,sender,nick,text,r,at);});
    // Handle automated PMs ourselves so TeamSpeak does not open a conversation
    // tab for every request. Ordinary private messages retain default handling.
    return mode==TextMessageTarget_CLIENT ? 1 : 0;
}
EXPORT void ts3plugin_onClientMoveEvent(uint64 s,anyID id,uint64 old,uint64 next,int,const char*){moved(s,id,old,next);}
EXPORT void ts3plugin_onClientMoveMovedEvent(uint64 s,anyID id,uint64 old,uint64 next,int,anyID,const char*,const char*,const char*){moved(s,id,old,next);}
EXPORT void ts3plugin_onClientMoveTimeoutEvent(uint64 s,anyID id,uint64 old,uint64 next,int,const char*){moved(s,id,old,next);}
EXPORT void ts3plugin_onClientKickFromChannelEvent(uint64 s,anyID id,uint64 old,uint64 next,int,anyID,const char*,const char*,const char*){moved(s,id,old,next);}
EXPORT void ts3plugin_onClientKickFromServerEvent(uint64 s,anyID id,uint64 old,uint64 next,int,anyID,const char*,const char*,const char*){moved(s,id,old,next);}
EXPORT void ts3plugin_onClientBanFromServerEvent(uint64 s,anyID id,uint64 old,uint64 next,int,anyID,const char*,const char*,uint64,const char*){moved(s,id,old,next);}
