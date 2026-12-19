#include <QtCore/QtCore>
#include <QtWidgets/QtWidgets>
#include <ts3_functions.h>
#include <cstdlib>

#define EXPORT extern "C" __declspec(dllexport)

namespace {
TS3Functions api{};
QObject* context=nullptr;
QMutex contextLock;
QString marker;
QString settingsPath;
QColor speakerColor;
QPointer<QColorDialog> colorDialog;
struct Controls {
    QPointer<QTabWidget> tabs;
    QPointer<QToolButton> button;
};
QVector<Controls> controls;

// A persistent, invisible installation marker distinguishes these local entries
// from user chat. It survives plugin reloads without changing the visible line.
void loadSettings(){
    char config[4096]{};
    api.getConfigPath(config,sizeof(config));
    settingsPath=QDir(QString::fromUtf8(config)).filePath("ts-blabbr-xa.ini");
    QSettings settings(settingsPath,QSettings::IniFormat);
    speakerColor=QColor(settings.value("speakerColor","green").toString());
    if(!speakerColor.isValid())speakerColor=QColor("green");
    QString key=settings.value("marker").toString();
    if(key.size()!=32){
        key=QUuid::createUuid().toString(QUuid::Id128);
        settings.setValue("marker",key);
        settings.sync();
    }
    QString result(QChar(0x2063));
    for(QChar c:key)result+=QChar(0xfe00+QString(c).toInt(nullptr,16));
    marker=result+QChar(0x2063);
}
bool separator(QChar c){return c==QChar::ParagraphSeparator || c==QChar::LineSeparator || c=='\n';}
bool legacySpeaker(QTextDocument* doc,int start,const QString& line){
    // Older Lua output has no marker. Only accept its exact, standalone styled
    // timestamp plus linked green name. Ordinary chat also has a sender prefix.
    static const QRegularExpression pattern(R"(^[\s\x{fffc}]*(?:<\d\d:\d\d:\d\d>\s*)?:: (<\d\d:\d\d:\d\d>) (.+)$)");
    auto m=pattern.match(line);
    if(!m.hasMatch())return false;
    auto fmt=[&](int offset){
        QTextCursor c(doc);c.setPosition(start+offset);
        c.movePosition(QTextCursor::NextCharacter,QTextCursor::KeepAnchor);
        return c.charFormat();
    };
    const int name=m.capturedStart(2);
    auto time=fmt(m.capturedStart(1)),link=fmt(name);
    if(time.isAnchor() || time.foreground().color()!=QColor("#949BA4") ||
       !link.isAnchor() || !link.anchorHref().startsWith("client://") ||
       link.foreground().color()!=QColor("green"))return false;
    for(int offset=name+1;offset<line.size();++offset)
        if(fmt(offset).anchorHref()!=link.anchorHref())return false;
    return true;
}
// Qt keeps the client and channel anchors when it renders TeamSpeak's event HTML.
bool serverEvent(QTextDocument* doc,int start,const QString& line){
    auto block=doc->findBlock(start);
    const int end=start+line.size();
    QString before,after,tail,token;
    bool client=false,channel=false,serverLink=false;
    for(auto it=block.begin();!it.atEnd();++it){
        auto frag=it.fragment();
        int left=qMax(start,frag.position()), right=qMin(end,frag.position()+frag.length());
        if(right<=left)continue;
        const QString part=line.mid(left-start,right-left);
        const auto format=frag.charFormat();
        const QString link=format.anchorHref();
        if(!link.isEmpty()){
            if(token!=link){
                if(!client && link.startsWith("client://"))client=true;
                else if(client && !channel && link.startsWith("channelid://")){
                    channel=true;
                    serverLink=(link=="channelid://0");
                }
                else return false;
            }
            token=link;
        }else{
            token.clear();
            if(channel)tail+=part;
            if(!client)before+=part;
            else if(!channel)after+=part;
        }
    }
    static const QRegularExpression prefix(R"(^[\s\x{fffc}]*(?:<[^<>\r\n]+>\s*)?$)");
    static const QString basicAssignment=QStringLiteral("Channel group \"Basic\" was assigned to ");
    if(client && serverLink && before.endsWith(basicAssignment))
        return prefix.match(before.left(before.size()-basicAssignment.size())).hasMatch()
            && after==" by " && tail.trimmed()==".";
    if(!client || !tail.trimmed().isEmpty() || !prefix.match(before).hasMatch())return false;
    if(channel)return after.trimmed()=="connected to channel";
    static const QRegularExpression departure(R"(^(?:disconnected|dropped)(?:\s+\(.*\))?$)");
    return departure.match(after.trimmed()).hasMatch();
}

bool voiceLine(QTextDocument* doc,int start,const QString& line){
    int mark=line.indexOf(marker+":: ");
    static const QRegularExpression systemPrefix(R"(^[\s\x{fffc}]*(?:<\d\d:\d\d:\d\d>\s*)?$)");
    return (mark>=0 && line.endsWith(marker) && systemPrefix.match(line.left(mark)).hasMatch())
        || legacySpeaker(doc,start,line);
}

using LineMatch=bool(*)(QTextDocument*,int,const QString&);
int clearLines(QTextEdit* edit,LineMatch matches){
    auto* doc=edit->document();
    QString text=doc->toRawText();
    QVector<QPair<int,int>> spans;
    int count=0;
    for(int start=0;start<text.size();){
        int end=start;
        while(end<text.size() && !separator(text[end]))++end;
        QString line=text.mid(start,end-start);
        if(matches(doc,start,line)){
            int last=end<text.size()?end+1:end;
            if(!spans.isEmpty() && spans.last().second==start)spans.last().second=last;
            else spans.append({start,last});
            ++count;
        }
        start=end+1;
    }
    if(spans.isEmpty())return 0;
    auto* scroll=edit->verticalScrollBar();
    const bool atBottom=scroll->value()==scroll->maximum();
    QTextCursor top=edit->cursorForPosition(QPoint(0,0));
    const int topPixel=edit->cursorRect(top).top();
    QTextCursor c(doc);c.beginEditBlock();
    for(auto it=spans.crbegin();it!=spans.crend();++it){
        int first=it->first;
        if(it->second==text.size() && !separator(text.back()) && first>0 && separator(text[first-1]))--first;
        c.setPosition(first);c.setPosition(it->second,QTextCursor::KeepAnchor);c.removeSelectedText();
    }
    c.endEditBlock();
    if(atBottom)scroll->setValue(scroll->maximum());
    else scroll->setValue(scroll->value()+edit->cursorRect(top).top()-topPixel);
    return count;
}
QTextEdit* chatOutput(QWidget* page){
    if(!page)return nullptr;
    auto* edit=qobject_cast<QTextEdit*>(page);
    if(!edit){
        for(auto* child:page->findChildren<QTextEdit*>()){
            if(child->inherits("ChatTab") || child->objectName()=="ChatTab"){
                edit=child;
                break;
            }
        }
    }
    return edit && edit->isReadOnly() && (edit->inherits("ChatTab") || edit->objectName()=="ChatTab")?edit:nullptr;
}
class ClearButton final : public QToolButton {
public:
    ClearButton(QTextEdit* edit,bool server) : QToolButton(edit), viewport(edit->viewport()){
        setObjectName(server?"tsBlabbrXaClearServer":"tsBlabbrXaClear");
        setAccessibleName(server?"Clear client connection events":"Clear voice logs");
        setToolTip(server?"Clear client connects, disconnects, drops and automatic Basic channel group assignments from this server tab":"Remove speaker entries from this channel's displayed chat");
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(34,34);
        setCursor(Qt::PointingHandCursor);
        position();
        viewport->installEventFilter(this);
        connect(this,&QToolButton::clicked,this,[edit,server]{clearLines(edit,server?serverEvent:voiceLine);});
        show();
        raise();
    }
private:
    QWidget* viewport;
    void position(){
        const QRect area=viewport->geometry();
        move(qMax(area.left(),area.right()+1-width()-2),area.top()+2);
    }
    bool eventFilter(QObject* watched,QEvent* event) override {
        if(watched==viewport && (event->type()==QEvent::Resize || event->type()==QEvent::Move))position();
        return false;
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        for(int inset=1;inset<=3;++inset){
            p.setBrush(QColor(0,0,0,24*inset));
            p.drawRoundedRect(QRectF(inset,inset+1,34-2*inset,33-2*inset),7,7);
        }
        p.setPen(QColor("#727a86"));
        p.setBrush(isDown()?QColor("#202329"):underMouse()?QColor("#484e59"):QColor("#353940"));
        p.drawRoundedRect(QRectF(3.5,2.5,27,27),5,5);
        p.setPen(QPen(QColor("#f0f2f5"),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(12.5,13,9,10),1.5,1.5);
        p.drawLine(QPointF(11,11),QPointF(23,11));
        p.drawLine(QPointF(15,9),QPointF(19,9));
        p.drawLine(QPointF(15.5,15.5),QPointF(15.5,20));
        p.drawLine(QPointF(18.5,15.5),QPointF(18.5,20));
    }
};
void attach(QTabWidget* tabs){
    for(int i=controls.size()-1;i>=0;--i)if(!controls[i].button)controls.removeAt(i);
    for(int index=0;index<qMin(2,tabs->count());++index){
        auto* edit=chatOutput(tabs->widget(index));
        const bool server=index==0;
        if(edit && !edit->findChild<QToolButton*>(server?"tsBlabbrXaClearServer":"tsBlabbrXaClear",Qt::FindDirectChildrenOnly))
            controls.append({tabs,new ClearButton(edit,server)});
    }
}
void discover(){
    for(auto* widget:QApplication::allWidgets()){
        if(widget->isVisible() && widget->inherits("ChatTabWidget")){
            if(auto* tabs=qobject_cast<QTabWidget*>(widget))attach(tabs);
        }
    }
}
class ChatWatch final : public QObject {
    bool eventFilter(QObject* object,QEvent* event) override {
        if(event->type()==QEvent::Show && (object->inherits("ChatTab") || object->inherits("ChatTabWidget"))){
            QPointer<QWidget> shown=qobject_cast<QWidget*>(object);
            QTimer::singleShot(0,this,[shown]{
                for(auto* w=shown.data();w;w=w->parentWidget()){
                    if(w->inherits("ChatTabWidget")){
                        if(auto* tabs=qobject_cast<QTabWidget*>(w))attach(tabs);
                        break;
                    }
                }
            });
        }
        return false;
    }
};
QString safeDisplay(QString name){
    // Keep each event on one visual log line. Literal brackets in a nickname
    // must not create BBCode that can change the surrounding transcript.
    return name.replace('[',QChar(0xff3b)).replace(']',QChar(0xff3d))
               .replace(QRegularExpression("[\\r\\n\\x{2028}\\x{2029}]")," ");
}
}
EXPORT const char* ts3plugin_name(){return "TS-Blabbr XA";}
EXPORT const char* ts3plugin_version(){return "1.2.1";}
EXPORT const char* ts3plugin_author(){return "XA";}
EXPORT const char* ts3plugin_description(){return "Local speaker logs with separate clear buttons for channel voice entries and server connection events.";}
EXPORT int ts3plugin_apiVersion(){return 26;}
EXPORT void ts3plugin_setFunctionPointers(TS3Functions f){api=f;}
EXPORT int ts3plugin_init(){
    if(!qApp || qApp->thread()!=QThread::currentThread())return 1;
    loadSettings();
    {QMutexLocker lock(&contextLock);context=new ChatWatch;}
    qApp->installEventFilter(context);
    QTimer::singleShot(0,context,discover);
    return 0;
}
EXPORT int ts3plugin_offersConfigure(){return PLUGIN_OFFERS_CONFIGURE_QT_THREAD;}
EXPORT void ts3plugin_configure(void*,void* parent){
    if(!colorDialog){
        auto* dialog=new QColorDialog(speakerColor,static_cast<QWidget*>(parent));
        colorDialog=dialog;
        dialog->setOption(QColorDialog::DontUseNativeDialog);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle("TS-Blabbr XA - Speaker name color");
        QObject::connect(dialog,&QColorDialog::colorSelected,dialog,[](const QColor& color){
            speakerColor=color;
            QSettings settings(settingsPath,QSettings::IniFormat);
            settings.setValue("speakerColor",color.name());
        });
    }
    colorDialog->show();
    colorDialog->raise();
    colorDialog->activateWindow();
}
EXPORT void ts3plugin_shutdown(){
    delete colorDialog.data();
    QObject* old;
    {QMutexLocker lock(&contextLock);old=context;context=nullptr;}
    delete old;
    for(auto& c:controls)delete c.button.data();
    controls.clear();
}
EXPORT void ts3plugin_onTalkStatusChangeEvent(uint64 server,int status,int,anyID id){
    if(status!=STATUS_TALKING)return;
    char name[1024]{};char* raw=nullptr;
    if(api.getClientDisplayName(server,id,name,sizeof(name)) ||
       api.getClientVariableAsString(server,id,CLIENT_UNIQUE_IDENTIFIER,&raw) || !raw)return;
    QByteArray uid(raw);api.freeMemory(raw);
    if(uid.isEmpty() || uid.contains(']') || uid.contains('['))return;
    auto display=safeDisplay(QString::fromUtf8(name));
    const QString time=QTime::currentTime().toString("HH:mm:ss");
    QMutexLocker lock(&contextLock);
    if(context)QMetaObject::invokeMethod(context,[=]{
        auto text=marker+":: [color=#949BA4]<"+time+">[/color] [URL=client://"+QString::number(id)+"/"+
                  QString::fromLatin1(uid)+"][color="+speakerColor.name()+"]"+display+"[/color][/URL]"+marker;
        api.printMessage(server,text.toUtf8(),PLUGIN_MESSAGE_TARGET_CHANNEL);
    },Qt::QueuedConnection);
}
