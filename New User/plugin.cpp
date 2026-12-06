#include <QtWidgets/QtWidgets>
#include <ts3_functions.h>
#include <teamspeak/public_rare_definitions.h>
#include <memory>
#include "guestrow.h"

#define EXPORT extern "C" __declspec(dllexport)

namespace {
TS3Functions api{};
QString configPath;
QColor nameColor("#ff5555");
QString warning=QString(QChar(0x26a0));
QPointer<QDialog> settingsDialog;
struct Guests {
    // Rows are matched using both their displayed client and channel names.
    QHash<QString,QSet<QString>> channels;
};
QString stringField(uint64 server,anyID client,size_t field){
    char* raw=nullptr;
    if(api.getClientVariableAsString(server,client,field,&raw) || !raw)return {};
    QString result=QString::fromUtf8(raw);api.freeMemory(raw);return result;
}
Guests guestList(uint64 server){
    Guests result;
    int status=0;
    if(!server || api.getConnectionStatus(server,&status) || status!=STATUS_CONNECTION_ESTABLISHED)return result;
    unsigned int group=0;
    uint64 defaultGroup=0;
    char groupName[256]{};
    if(!api.getServerVariableAsUInt64(server,VIRTUALSERVER_DEFAULT_SERVER_GROUP,&defaultGroup) &&
       defaultGroup && defaultGroup<=UINT_MAX &&
       !api.getServerGroupNameByID(server,static_cast<unsigned int>(defaultGroup),groupName,sizeof(groupName)) &&
       QString::fromUtf8(groupName).compare("Guest",Qt::CaseInsensitive)==0)
        group=static_cast<unsigned int>(defaultGroup);
    else if(api.getServerGroupIDByName(server,"Guest",&group) || !group)return result;

    const QByteArray guestId=QByteArray::number(group);
    anyID* clients=nullptr;
    if(api.getClientList(server,&clients) || !clients)return result;
    QHash<QString,QHash<QString,int>> matches;
    QHash<uint64,QString> channelNames;
    for(auto ptr=clients;*ptr;++ptr){
        uint64 channel=0;
        if(api.getChannelOfClient(server,*ptr,&channel))continue;
        if(!channelNames.contains(channel)){
            char* raw=nullptr;
            if(api.getChannelVariableAsString(server,channel,CHANNEL_NAME,&raw) || !raw)continue;
            channelNames.insert(channel,QString::fromUtf8(raw));api.freeMemory(raw);
        }
        const auto channelName=channelNames.value(channel);
        auto groups=stringField(server,*ptr,CLIENT_SERVERGROUPS).toLatin1().split(',');
        bool guest=false;
        for(auto id:groups)if(id.trimmed()==guestId){guest=true;break;}
        QSet<QString> aliases{stringField(server,*ptr,CLIENT_NICKNAME)};
        char display[1024]{};
        if(!api.getClientDisplayName(server,*ptr,display,sizeof(display)))aliases.insert(QString::fromUtf8(display));
        aliases.remove(QString());
        for(const auto& alias:aliases){
            // A non-guest sharing a display alias makes this match ambiguous.
            auto& flags=matches[channelName][alias];flags|=guest?1:2;
        }
    }
    api.freeMemory(clients);
    for(auto ch=matches.cbegin();ch!=matches.cend();++ch)
        for(auto it=ch->cbegin();it!=ch->cend();++it)
            if(it.value()==1)result.channels[ch.key()].insert(it.key());
    return result;
}

class Highlight final : public QStyledItemDelegate {
    QPointer<QAbstractItemDelegate> native,previous;
public:
    Guests guests;
    QTreeView* tree;
    explicit Highlight(QTreeView* view):QStyledItemDelegate(view),
        previous(view->itemDelegateForColumn(0)),tree(view){
        native=previous?previous.data():view->itemDelegate();
        view->setItemDelegateForColumn(0,this);
    }
    void detach(){
        if(tree->itemDelegateForColumn(0)==this)tree->setItemDelegateForColumn(0,previous);
        tree->viewport()->update();
    }
    void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override{
        if(!native){QStyledItemDelegate::paint(painter,option,index);return;}
        const auto channel=guests.channels.constFind(index.parent().data().toString());
        if(channel!=guests.channels.cend() && channel->contains(index.data().toString())){
            std::unique_ptr<QMimeData> mime(index.model()->mimeData({index}));
            if(!mime || !mime->hasFormat("ts3/treeitem_channel") || mime->hasFormat("ts3/treeitem_client")){
                GuestRowDevice device(*painter,option.rect,nameColor,warning);
                QPainter styled(&device);
                styled.setFont(painter->font());styled.setPen(painter->pen());styled.setBrush(painter->brush());
                styled.setRenderHints(painter->renderHints());
                native->paint(&styled,option,index);
                return;
            }
        }
        native->paint(painter,option,index);
    }
    QSize sizeHint(const QStyleOptionViewItem& o,const QModelIndex& i) const override{
        return native?native->sizeHint(o,i):QStyledItemDelegate::sizeHint(o,i);
    }
    QWidget* createEditor(QWidget* parent,const QStyleOptionViewItem& o,const QModelIndex& i) const override{
        return native?native->createEditor(parent,o,i):nullptr;
    }
    void destroyEditor(QWidget* w,const QModelIndex& i) const override{if(native)native->destroyEditor(w,i);}
    void setEditorData(QWidget* w,const QModelIndex& i) const override{if(native)native->setEditorData(w,i);}
    void setModelData(QWidget* w,QAbstractItemModel* m,const QModelIndex& i) const override{if(native)native->setModelData(w,m,i);}
    void updateEditorGeometry(QWidget* w,const QStyleOptionViewItem& o,const QModelIndex& i) const override{if(native)native->updateEditorGeometry(w,o,i);}
    bool editorEvent(QEvent* e,QAbstractItemModel* m,const QStyleOptionViewItem& o,const QModelIndex& i) override{return native && native->editorEvent(e,m,o,i);}
    bool helpEvent(QHelpEvent* e,QAbstractItemView* v,const QStyleOptionViewItem& o,const QModelIndex& i) override{return native && native->helpEvent(e,v,o,i);}
};

class Controller final : public QObject {
    QList<QPointer<Highlight>> delegates;
public:
    QTimer timer;
    Controller(){
        connect(&timer,&QTimer::timeout,this,[this]{refresh();});
        timer.start(1500);
    }
    ~Controller(){for(auto& d:delegates)if(d){d->detach();delete d.data();}}
    void refresh(){
        const auto guests=guestList(api.getCurrentServerConnectionHandlerID());
        for(int i=delegates.size()-1;i>=0;--i)if(!delegates[i])delegates.removeAt(i);
        for(auto* widget:QApplication::allWidgets()){
            if(widget->objectName()!="ServerTreeView" || !widget->isVisible())continue;
            auto* view=qobject_cast<QTreeView*>(widget);if(!view || !view->itemDelegate())continue;
            Highlight* found=nullptr;
            for(auto& d:delegates)if(d->tree==view){found=d;break;}
            if(!found){found=new Highlight(view);delegates.append(found);}
            found->guests=guests;view->viewport()->update();
        }
    }
};
Controller* controller=nullptr;
void configure(){
    if(settingsDialog){settingsDialog->show();settingsDialog->raise();return;}
    auto* dialog=new QDialog;
    settingsDialog=dialog;dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->setWindowTitle("New User settings");
    auto* form=new QFormLayout(dialog);
    auto* color=new QLineEdit(nameColor.name());form->addRow("Guest name color",color);
    auto* symbol=new QLineEdit(warning);symbol->setPlaceholderText("Leave empty to show the microphone");form->addRow("Warning emoji",symbol);
    auto* hint=new QLabel("Enter a color such as #ff5555 and paste the emoji to show beside Guest users.");
    hint->setWordWrap(true);form->addRow(hint);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);form->addRow(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
    QObject::connect(buttons,&QDialogButtonBox::accepted,dialog,[=]{
        QColor chosen(color->text().trimmed());
        if(!chosen.isValid()){hint->setText("Enter a valid color, such as #ff5555.");return;}
        QSettings cfg(configPath,QSettings::IniFormat);
        cfg.setValue("color",chosen.name());cfg.setValue("emoji",symbol->text().trimmed());cfg.sync();
        if(cfg.status()!=QSettings::NoError){hint->setText("Could not save settings.");return;}
        nameColor=chosen;warning=symbol->text().trimmed();controller->refresh();dialog->accept();
    });
    dialog->show();
}
}
EXPORT const char* ts3plugin_name(){return "New User";}
EXPORT const char* ts3plugin_version(){return "1.0.1";}
EXPORT const char* ts3plugin_author(){return "XA";}
EXPORT int ts3plugin_apiVersion(){return 26;}
EXPORT const char* ts3plugin_description(){return "Highlight Guest server-group members in the channel tree.";}
EXPORT void ts3plugin_setFunctionPointers(TS3Functions f){api=f;}
EXPORT int ts3plugin_init(){
    if(!qApp || qApp->thread()!=QThread::currentThread())return 1;
    char path[4096]{};api.getConfigPath(path,sizeof(path));configPath=QDir(QString::fromUtf8(path)).filePath("new-user.ini");
    QSettings cfg(configPath,QSettings::IniFormat);
    nameColor=QColor(cfg.value("color","#ff5555").toString());if(!nameColor.isValid())nameColor=QColor("#ff5555");
    warning=cfg.value("emoji",QString(QChar(0x26a0))).toString();
    controller=new Controller;return 0;
}
EXPORT int ts3plugin_offersConfigure(){return PLUGIN_OFFERS_CONFIGURE_QT_THREAD;}
EXPORT void ts3plugin_configure(void*,void*){configure();}
EXPORT void ts3plugin_shutdown(){delete settingsDialog.data();delete controller;controller=nullptr;}
