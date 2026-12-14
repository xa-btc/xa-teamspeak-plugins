#pragma once
#include <QtCore/QtCore>
#include <QtSql/QtSql>
#include <stdexcept>
#include <algorithm>

struct Room {
    QString server, channel, name;
    bool valid() const { return !server.isEmpty() && !channel.isEmpty(); }
    bool operator==(const Room& r) const { return server==r.server && channel==r.channel; }
};
struct Total {
    QString uid, name;
    qint64 ms=0, turns=0, messages=0, words=0;
};
struct Stay {
    QString key,uid,name;
    Room room;
    qint64 start,end;
};
struct Occupancy {
    qint64 start=0, step=0;
    QVector<int> peaks; // -1 means there were no observations in the interval.
};
inline const QStringList rollingPeriods{"24h","7d","30d","90d","180d","360d","all"};
inline QString canonicalPeriod(QString period){
    period=period.toLower().trimmed();
    if(period=="day")return "24h";
    if(period=="week")return "7d";
    if(period=="month")return "30d";
    return period;
}
inline QDateTime periodStart(const QString& period,const QDateTime& end){
    const auto key=canonicalPeriod(period);
    if(key=="all")return {};
    if(!rollingPeriods.contains(key))throw std::invalid_argument("Unknown timeframe");
    const int days=key=="24h"?1:key.left(key.size()-1).toInt();
    return end.addSecs(-qint64(days)*86400);
}
inline int wordCount(QString text) {
    static const QRegularExpression tags(R"(\[/?(?:b|i|u|s|url|color|size)(?:=[^\]]*)?\])", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression words(R"([\p{L}\p{N}][\p{L}\p{M}\p{N}]*(?:['’-][\p{L}\p{N}][\p{L}\p{M}\p{N}]*)*)");
    text.remove(tags);
    auto it=words.globalMatch(text);
    int count=0;
    while (it.hasNext()) { it.next(); ++count; }
    return count;
}
class Store {
    const QString connection="xa_ts3_activity_tracking";
    QSqlDatabase db;
    QSqlQuery run(const QString& sql,const QVariantList& args={}) {
        QSqlQuery q(db);
        if (!q.prepare(sql)) throw std::runtime_error(q.lastError().text().toStdString());
        for (auto& a:args) q.addBindValue(a);
        if (!q.exec()) throw std::runtime_error(q.lastError().text().toStdString());
        return q;
    }
public:
    void open(const QString& file) {
        db=QSqlDatabase::addDatabase("QSQLITE",connection);
        db.setDatabaseName(file);
        if (!db.open()) throw std::runtime_error(db.lastError().text().toStdString());
        run("CREATE TABLE IF NOT EXISTS totals(server TEXT,channel TEXT,day TEXT,uid TEXT,name TEXT,ms INTEGER DEFAULT 0,turns INTEGER DEFAULT 0,messages INTEGER DEFAULT 0,words INTEGER DEFAULT 0,PRIMARY KEY(server,channel,day,uid))");
        run("CREATE TABLE IF NOT EXISTS activity_detail(server TEXT,channel TEXT,day TEXT,uid TEXT,stamp INTEGER,ms INTEGER,turns INTEGER,messages INTEGER,words INTEGER)");
        run("CREATE INDEX IF NOT EXISTS detail_day ON activity_detail(server,channel,day,uid,stamp)");
        run("CREATE TABLE IF NOT EXISTS rooms(server TEXT,channel TEXT,name TEXT,PRIMARY KEY(server,channel))");
        run("CREATE TABLE IF NOT EXISTS account_links(server TEXT NOT NULL,alias TEXT NOT NULL,main TEXT NOT NULL,PRIMARY KEY(server,alias))");
        run("CREATE INDEX IF NOT EXISTS totals_identity ON totals(server,uid,day DESC)");
        run("CREATE VIEW IF NOT EXISTS linked_totals AS SELECT t.*,COALESCE(l.main,t.uid) AS account FROM totals t LEFT JOIN account_links l ON l.server=t.server AND l.alias=t.uid");
        run("CREATE TABLE IF NOT EXISTS stays(id TEXT PRIMARY KEY,server TEXT,channel TEXT,uid TEXT,name TEXT,start INTEGER,end INTEGER)");
        run("CREATE INDEX IF NOT EXISTS stays_room ON stays(server,channel,end)");
        run("CREATE TABLE IF NOT EXISTS occupancy(server TEXT,channel TEXT,minute INTEGER,peak INTEGER NOT NULL,PRIMARY KEY(server,channel,minute))");
    }
    ~Store() {
        if (db.isValid()) db.close();
        db=QSqlDatabase();
        QSqlDatabase::removeDatabase(connection);
    }
    void room(const Room& r) { run("INSERT OR REPLACE INTO rooms VALUES(?,?,?)",{r.server,r.channel,r.name}); }
    void saveStays(const QList<Stay>& batch){
        if(batch.isEmpty())return;
        if(!db.transaction())throw std::runtime_error(db.lastError().text().toStdString());
        try{
            for(const auto& v:batch)
                run("INSERT OR REPLACE INTO stays VALUES(?,?,?,?,?,?,?)",{v.key,v.room.server,v.room.channel,v.uid,v.name,v.start,v.end});
            if(!db.commit())throw std::runtime_error(db.lastError().text().toStdString());
        }catch(...){db.rollback();throw;}
    }
    QList<Total> longest(const Room& room,const QString& period,const QDateTime& at){
        const auto cutoff=periodStart(period,at);
        const qint64 first=cutoff.isValid()?cutoff.toMSecsSinceEpoch():0;
        const auto last=at.toMSecsSinceEpoch();
        auto q=run("SELECT COALESCE(l.main,s.uid) AS account,COALESCE((SELECT n.name FROM totals n WHERE n.server=s.server AND n.uid=COALESCE(l.main,s.uid) ORDER BY day DESC LIMIT 1),(SELECT v.name FROM stays v WHERE v.server=s.server AND v.uid=COALESCE(l.main,s.uid) ORDER BY end DESC LIMIT 1),s.name),MAX(MIN(s.end,?)-MAX(s.start,?)),COUNT(*) FROM stays s LEFT JOIN account_links l ON s.server=l.server AND s.uid=l.alias WHERE s.server=? AND s.channel=? AND s.end>=? AND s.start<=? GROUP BY account ORDER BY 3 DESC,account",
                   {last,first,room.server,room.channel,first,last});
        QList<Total> result;
        while(q.next())result.append({q.value(0).toString(),q.value(1).toString(),q.value(2).toLongLong(),q.value(3).toLongLong()});
        return result;
    }
    QList<Total> connectedTotals(const Room& room,const QString& period,const QDateTime& at,const QSet<QString>& excluded={}){
        const auto cutoff=periodStart(period,at);
        const qint64 first=cutoff.isValid()?cutoff.toMSecsSinceEpoch():0;
        const auto last=at.toMSecsSinceEpoch();
        auto q=run("SELECT COALESCE(l.main,s.uid) AS account,s.start,s.end,s.uid,s.name FROM stays s "
                   "LEFT JOIN account_links l ON l.server=s.server AND l.alias=s.uid "
                   "WHERE s.server=? AND s.channel=? AND s.end>? AND s.start<? AND s.end>s.start "
                   "ORDER BY account,s.start,s.end,s.id",{room.server,room.channel,first,last});
        // Rank recorded visits independently of the current roster. Merge overlaps per linked account.
        QList<Total> result;
        QHash<QString,QString> aliasNames;
        qint64 covered=first;
        while(q.next()){
            const auto account=q.value(0).toString(),uid=q.value(3).toString();
            if(excluded.contains(uid) || excluded.contains(account))continue;
            if(result.isEmpty() || result.last().uid!=account){
                result.append(Total{account,{}});
                covered=first;
            }
            auto& total=result.last();
            const auto name=q.value(4).toString();
            if(!name.isEmpty()){
                if(uid==account)total.name=name;
                else aliasNames.insert(account,name);
            }
            const auto start=qMax(covered,q.value(1).toLongLong()),end=qMin(last,q.value(2).toLongLong());
            if(end>start)total.ms+=end-start;
            covered=qMax(covered,end);
        }
        // A linked alias may be the only identity that visited this room in the window.
        for(auto& total:result){
            if(!total.name.isEmpty())continue;
            auto names=run("SELECT name FROM (SELECT name,day AS date FROM totals WHERE server=? AND uid=? "
                           "UNION ALL SELECT name,date(end/1000,'unixepoch','localtime') FROM stays WHERE server=? AND uid=?) "
                           "WHERE name<>'' ORDER BY date DESC LIMIT 1",{room.server,total.uid,room.server,total.uid});
            total.name=names.next()?names.value(0).toString():aliasNames.value(total.uid,"Unknown user");
        }
        std::stable_sort(result.begin(),result.end(),[](const Total& a,const Total& b){return a.ms>b.ms;});
        return result;
    }
    void sample(const Room& r,qint64 minute,int count) {
        run("INSERT OR REPLACE INTO occupancy VALUES(?,?,?,MAX(?,COALESCE((SELECT peak FROM occupancy WHERE server=? AND channel=? AND minute=?),0)))",
            {r.server,r.channel,minute,count,r.server,r.channel,minute});
    }
    Occupancy occupancy(const Room& r,const QString& period,QDateTime end) {
        const auto last=end.toSecsSinceEpoch()/60;
        auto cutoff=periodStart(period,end);
        qint64 first=0;
        if(cutoff.isValid())first=cutoff.toMSecsSinceEpoch()/60000;
        else {
            auto q=run("SELECT MIN(minute) FROM occupancy WHERE server=? AND channel=? AND minute<=?",{r.server,r.channel,last});
            if(!q.next() || q.value(0).isNull())return {};
            first=q.value(0).toLongLong();
        }
        qint64 span=qMax<qint64>(1,last-first+1),step=1;
        for(int candidate:{1,5,15,30,60,180,360,720,1440,10080,43200}){
            step=candidate;
            if(span<=step*48)break;
        }
        if(span>step*48)step=(span+47)/48;
        Occupancy o{first,step,QVector<int>(int((span+step-1)/step),-1)};
        auto q=run("SELECT (minute-?)/? AS bucket,MAX(peak) FROM occupancy WHERE server=? AND channel=? AND minute BETWEEN ? AND ? GROUP BY bucket",
                   {first,step,r.server,r.channel,first,last});
        while(q.next())o.peaks[q.value(0).toInt()]=q.value(1).toInt();
        return o;
    }
    QList<Room> rooms() {
        QList<Room> out;
        auto q=run("SELECT server,channel,name FROM rooms ORDER BY name,server,channel");
        while(q.next()) out.append({q.value(0).toString(),q.value(1).toString(),q.value(2).toString()});
        return out;
    }
    void add(const Room& r,const QDate& day,const Total& t,const QDateTime& observed={}) {
        QVariantList key{r.server,r.channel,day.toString(Qt::ISODate),t.uid};
        if (!db.transaction()) throw std::runtime_error(db.lastError().text().toStdString());
        try {
            run("INSERT OR IGNORE INTO totals(server,channel,day,uid) VALUES(?,?,?,?)",key);
            if(observed.isValid()){
                QVariantList detail=key;
                detail<<observed.toMSecsSinceEpoch()<<t.ms<<t.turns<<t.messages<<t.words;
                run("INSERT INTO activity_detail VALUES(?,?,?,?,?,?,?,?,?)",detail);
            }
            QVariantList values{t.name,t.ms,t.turns,t.messages,t.words};
            values.append(key);
            run("UPDATE totals SET name=?,ms=ms+?,turns=turns+?,messages=messages+?,words=words+? WHERE server=? AND channel=? AND day=? AND uid=?",values);
            if (!db.commit()) throw std::runtime_error(db.lastError().text().toStdString());
        } catch (...) { db.rollback(); throw; }
    }
    QString mainAccount(const QString& server,const QString& uid){
        auto q=run("SELECT main FROM account_links WHERE server=? AND alias=?",{server,uid});
        return q.next()?q.value(0).toString():uid;
    }
    QMap<QString,QString> accounts(const QString& server){
        QMap<QString,QString> result;
        auto sessions=run("SELECT uid,name FROM stays WHERE server=? ORDER BY end",{server});
        while(sessions.next())result.insert(sessions.value(0).toString(),sessions.value(1).toString());
        auto q=run("SELECT uid,name FROM totals WHERE server=? ORDER BY day,channel",{server});
        while(q.next())result.insert(q.value(0).toString(),q.value(1).toString());
        return result;
    }
    void linkAccounts(const QString& server,const QString& source,const QString& target){
        if(!db.transaction())throw std::runtime_error(db.lastError().text().toStdString());
        try{
            auto from=mainAccount(server,source),to=mainAccount(server,target);
            if(!from.startsWith("relay:") && to.startsWith("relay:"))qSwap(from,to);
            if(from!=to){
                run("UPDATE account_links SET main=? WHERE server=? AND main=?",{to,server,from});
                run("INSERT INTO account_links(server,alias,main) VALUES(?,?,?)",{server,from,to});
            }
            if(!db.commit())throw std::runtime_error(db.lastError().text().toStdString());
        }catch(...){db.rollback();throw;}
    }
    void deleteText(const Room& room,const QString& uid,const QString& period) {
        const auto now=QDateTime::currentDateTime();
        const auto cutoff=periodStart(period,now);
        const QString match="server=? AND channel=? AND (uid=? OR uid IN (SELECT alias FROM account_links WHERE server=? AND main=?))";
        QVariantList args{room.server,room.channel,uid,room.server,uid};
        QString full=match;
        if(cutoff.isValid()){
            full+=cutoff.time()==QTime(0,0)?" AND day>=?":" AND day>?";
            full+=" AND day<=?";
            args<<cutoff.date().toString(Qt::ISODate)<<now.date().toString(Qt::ISODate);
        }
        if(!db.transaction())throw std::runtime_error(db.lastError().text().toStdString());
        try{
            run("UPDATE totals SET messages=0,words=0 WHERE "+full,args);
            run("DELETE FROM activity_detail WHERE messages>0 AND "+full,args);
            if(cutoff.isValid() && cutoff.time()!=QTime(0,0)){
                QVariantList edge{room.server,room.channel,uid,room.server,uid,cutoff.date().toString(Qt::ISODate),cutoff.toMSecsSinceEpoch()};
                const QString where=match+" AND day=? AND stamp>=? AND messages>0";
                auto q=run("SELECT uid,SUM(messages),SUM(words) FROM activity_detail WHERE "+where+" GROUP BY uid",edge);
                while(q.next())run("UPDATE totals SET messages=messages-?,words=words-? WHERE server=? AND channel=? AND day=? AND uid=?",
                                   {q.value(1),q.value(2),room.server,room.channel,edge[5],q.value(0)});
                run("DELETE FROM activity_detail WHERE "+where,edge);
            }
            if(!db.commit())throw std::runtime_error(db.lastError().text().toStdString());
        }catch(...){db.rollback();throw;}
    }
    void importText(const Room& room,const QJsonObject& packet){
        const auto first=QDate::fromString(packet["start"].toString(),Qt::ISODate);
        const auto last=QDate::fromString(packet["end"].toString(),Qt::ISODate);
        auto rows=packet["rows"].toArray();
        if(!room.valid() || packet["format"]!="xa-activity-text-v1" || rows.isEmpty() ||
           !first.isValid() || !last.isValid() || first>last || last>=QDate::currentDate())
            throw std::runtime_error("Expected a completed-day Activity Tracking text history file.");
        if(!db.transaction())throw std::runtime_error(db.lastError().text().toStdString());
        try{
            QSet<QString> seen;
            for(const auto& value:rows){
                const auto row=value.toObject();
                const QString day=row["day"].toString(),platform=row["platform"].toString(),name=row["name"].toString().trimmed();
                const auto date=QDate::fromString(day,Qt::ISODate);
                const int messages=row["messages"].toInt(-1),words=row["words"].toInt(-1);
                if(!date.isValid() || day!=date.toString(Qt::ISODate) || date<first || date>last ||
                   (platform!="Discord" && platform!="Telegram") || name.isEmpty() || messages<1 || words<0)
                    throw std::runtime_error("Invalid sender, date or count in history.");
                const QString uid="relay:"+platform.toLower()+":"+name.normalized(QString::NormalizationForm_C).toCaseFolded();
                const auto key=day+uid;
                if(seen.contains(key))throw std::runtime_error("Duplicate sender and day in history.");
                seen.insert(key);
                QVariantList ids{room.server,room.channel,day,uid};
                run("INSERT OR IGNORE INTO totals(server,channel,day,uid) VALUES(?,?,?,?)",ids);
                run("DELETE FROM activity_detail WHERE server=? AND channel=? AND day=? AND uid=? AND messages>0",ids);
                QVariantList args{name+" ("+platform+")",messages,words};
                args.append(ids);
                run("UPDATE totals SET name=?,messages=?,words=? WHERE server=? AND channel=? AND day=? AND uid=?",args);
            }
            if(!db.commit())throw std::runtime_error(db.lastError().text().toStdString());
        }catch(...){db.rollback();throw;}
    }
    QList<Total> rows(const Room& r,const QString& period,bool voice,const QString& uid={},int limit=100,const QDateTime& at=QDateTime::currentDateTime()) {
        const auto cutoff=periodStart(period,at);
        QString source="SELECT uid,ms,turns,messages,words FROM totals WHERE server=? AND channel=?";
        QVariantList args{r.server,r.channel};
        if(cutoff.isValid()){
            const auto day=cutoff.date().toString(Qt::ISODate);
            const bool partial=cutoff.time()!=QTime(0,0);
            source+=partial?" AND day>?":" AND day>=?";
            source+=" AND day<=?";
            args<<day<<at.date().toString(Qt::ISODate);
            if(partial){
                // Daily totals cover the interior. Only measured events can be
                // attributed to the retained portion of the oldest day.
                source+=" UNION ALL SELECT uid,MAX(0,stamp+ms-MAX(stamp,?)),CASE WHEN stamp>=? THEN turns ELSE 0 END,messages,words FROM activity_detail WHERE server=? AND channel=? AND day=? AND (stamp>=? OR stamp+ms>?)";
                auto stamp=cutoff.toMSecsSinceEpoch();
                args<<stamp<<stamp<<r.server<<r.channel<<day<<stamp<<stamp;
            }
        }
        QString sql="WITH activity AS ("+source+"), ranked AS (SELECT COALESCE(l.main,a.uid) AS account,a.ms,a.turns,a.messages,a.words FROM activity a LEFT JOIN account_links l ON l.server=? AND l.alias=a.uid) SELECT t.account,(SELECT n.name FROM totals n WHERE n.server=? AND n.uid=t.account ORDER BY n.day DESC,n.channel DESC LIMIT 1),SUM(t.ms),SUM(t.turns),SUM(t.messages),SUM(t.words) FROM ranked t WHERE 1=1";
        args<<r.server<<r.server;
        if (!uid.isEmpty()) {sql+=" AND t.account=?";args<<mainAccount(r.server,uid);}
        sql+=" GROUP BY t.account";
        if(uid.isEmpty()) sql+=voice?" HAVING SUM(t.ms)>0":" HAVING SUM(t.messages)>0";
        sql+=voice?" ORDER BY SUM(t.ms) DESC,t.account LIMIT ?":" ORDER BY SUM(t.messages) DESC,t.account LIMIT ?";
        args<<limit;
        auto q=run(sql,args);
        QList<Total> out;
        while(q.next()) out.append({q.value(0).toString(),q.value(1).toString(),q.value(2).toLongLong(),q.value(3).toLongLong(),q.value(4).toLongLong(),q.value(5).toLongLong()});
        return out;
    }
};
