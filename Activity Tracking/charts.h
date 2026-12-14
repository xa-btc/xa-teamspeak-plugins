#pragma once
#include "store.h"
#include <QtGui/QtGui>

inline QString activityDuration(qint64 milliseconds){
    constexpr qint64 minute=60000, hour=60*minute, day=24*hour;
    if(milliseconds<hour)
        return QString::number(qMin(milliseconds/double(minute),59.9),'f',1)+" min";
    const bool days=milliseconds>=day;
    const double value=days?milliseconds/double(day):qMin(milliseconds/double(hour),23.9);
    auto number=QString::number(value,'f',1);
    if(number.endsWith(".0"))number.chop(2);
    if(days)return number+(number=="1"?" day":" days");
    return number+" hr";
}

struct ChartData {
    Room room;
    QString period;
    QList<Total> voice,text;
    Occupancy connections;
    int current=-1;
    QList<Total> connectedTime;
};

inline QImage activityCharts(const ChartData& data,bool voice,bool text,bool connections,bool showTime=false){
    if(!voice && !text && !connections && !showTime)return {};
    const int width=900;
    auto rankingHeight=[](int n){return 62+qMax(1,n)*30;};
    int height=98+(voice?rankingHeight(data.voice.size()):0)+(text?rankingHeight(data.text.size()):0)+(showTime?rankingHeight(data.connectedTime.size()):0)+(connections?224:0);
    QImage img(width,height,QImage::Format_RGB32);img.fill(QColor("#202226"));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    auto font=[&](int px,bool bold=false){
        QFont f("Segoe UI");f.setPixelSize(px);f.setBold(bold);p.setFont(f);
    };
    auto label=[&](QRect rect,const QString& value,QColor color,int align=Qt::AlignLeft){
        p.setPen(color);p.drawText(rect,align|Qt::AlignVCenter,p.fontMetrics().elidedText(value,Qt::ElideRight,rect.width()));
    };
    const QColor ink("#f2f3f5"),muted("#b5bac1"),track("#383b42");
    font(26,true);label({26,11,width-52,36},data.room.name,ink);
    font(15);label({26,50,width-52,25},QString("Channel activity  |  %1  |  %2").arg(data.period,QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm")),muted);
    int y=87;
    auto ranking=[&](const QList<Total>& rows,bool speech,const QString& title){
        font(19,true);label({26,y,840,26},title,ink);y+=36;
        const QColor color=speech?QColor("#8295ff"):QColor("#48c3ab");
        auto metric=[&](const Total& t){return speech?t.ms:t.messages;};
        auto max=rows.isEmpty()?1:qMax<qint64>(1,metric(rows.first()));
        font(15);
        for(int i=0;i<rows.size();++i){
            const auto& t=rows[i];
            label({26,y,253,26},QString("%1. %2").arg(i+1).arg(t.name),ink);
            p.fillRect(QRect(294,y+9,340,9),track);
            p.fillRect(QRect(294,y+9,qRound(340.0*metric(t)/max),9),color);
            QString v=speech?activityDuration(t.ms)
                            :QString::number(t.messages)+(t.messages==1?" message":" messages");
            label({645,y,228,26},v,ink,Qt::AlignRight);y+=30;
        }
        if(rows.isEmpty()){label({26,y,840,26},"No activity recorded",muted);y+=30;}
        y+=26;
    };
    if(voice)ranking(data.voice,true,"Top speakers");
    if(text)ranking(data.text,false,"Top texters");
    if(showTime)ranking(data.connectedTime,true,"Total connected time");
    if(connections){
        const auto& o=data.connections;
        font(19,true);label({26,y,520,26},"Connected users over time",ink);
        font(15);label({560,y,312,26},data.current>=0?QString("%1 connected now").arg(data.current):"Channel offline or unavailable",muted,Qt::AlignRight);
        y+=31;
        auto max=o.peaks.isEmpty()?-1:*std::max_element(o.peaks.begin(),o.peaks.end());
        if(max<0){label({26,y,840,42},"No occupancy samples in this period",muted);return img;}
        QString interval=o.step%1440==0?QString("%1 d").arg(o.step/1440):o.step%60==0?QString("%1 h").arg(o.step/60):QString("%1 min").arg(o.step);
        label({26,y,840,24},QString("Peak users per %1 interval  |  observed peak: %2  |  gaps: no sample").arg(interval).arg(max),muted);y+=37;
        const int x=68,w=796,h=92,base=y+h;
        int scale=qMax(1,max);
        font(13);label({20,y-9,37,18},QString::number(scale),muted,Qt::AlignRight);
        label({20,base-9,37,18},"0",muted,Qt::AlignRight);
        p.fillRect(x,y,w,1,track);p.fillRect(x,base,w,1,track);
        for(int i=0;i<o.peaks.size();++i){
            if(o.peaks[i]<0)continue;
            int left=x+i*w/o.peaks.size(),right=x+(i+1)*w/o.peaks.size();
            int bar=qMax(2,qRound(h*double(o.peaks[i])/scale));
            p.fillRect(left+1,base-bar,qMax(1,right-left-2),bar,QColor("#e4ac63"));
        }
        auto timeLabel=[&](qint64 minute){return QDateTime::fromSecsSinceEpoch(minute*60).toString("MMM d HH:mm");};
        label({x,base+6,360,22},timeLabel(o.start),muted);
        label({x+w-360,base+6,360,22},timeLabel(qMin(QDateTime::currentSecsSinceEpoch()/60,o.start+o.step*o.peaks.size()-1)),muted,Qt::AlignRight);
    }
    return img;
}
