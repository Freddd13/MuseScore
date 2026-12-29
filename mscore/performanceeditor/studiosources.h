// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mscore/workflow/studiotheme.h"
#include <QApplication>
#include <QHeaderView>
#include <QTreeWidget>
#include <QVariant>
#include <functional>

namespace Ms {
// Each row points into the reference player's project. Keep just identifiers
// here so that a rename, undo or move cannot silently retarget an operation.
class StudioSources final : public QTreeWidget {
    static constexpr int Identity = Qt::UserRole;
    static constexpr int Action = Qt::UserRole+1;
    static void flag(QTreeWidgetItem* row, int column, const char* key,
                     const QString& name, bool on) {
        row->setText(column,column==1?"M":"S");
        row->setTextAlignment(column,Qt::AlignCenter);
        row->setData(column,Action,QByteArray(key));
        row->setData(column,Qt::UserRole+2,on);
        row->setToolTip(column,(on ? tr("取消") : QString()) + name + " · " + row->text(0));
        row->setForeground(column,on ? QColor(column==1?"#E05A5A":"#E2B354") : StudioTheme::color("secondary"));
        row->setBackground(column,on ? QColor(column==1?"#3D2327":"#3A3120") : StudioTheme::color("field"));
    }
    static QString clock(double ms) {
        const int seconds=qMax(0,int(ms/1000.));
        return QString("%1:%2").arg(seconds/60).arg(seconds%60,2,10,QChar('0'));
    }
public:
    std::function<void(QString,QString)> chooseSource;
    std::function<void(QString,QByteArray,bool)> toggle;
    explicit StudioSources(QWidget* parent) : QTreeWidget(parent) {
        setObjectName("studioSources");
        setMinimumWidth(178);
        setMaximumWidth(420);
        setHeaderLabels({tr("音轨与片段"),tr("静音"),tr("独听")});
        header()->setStretchLastSection(false);
        header()->setSectionResizeMode(0,QHeaderView::Stretch);
        header()->setSectionResizeMode(1,QHeaderView::Fixed);
        header()->setSectionResizeMode(2,QHeaderView::Fixed);
        setColumnWidth(1,40);
        setColumnWidth(2,40);
        setIndentation(14);
        setFocusPolicy(Qt::NoFocus);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setSelectionMode(QAbstractItemView::NoSelection);
        setTextElideMode(Qt::ElideMiddle);
        setExpandsOnDoubleClick(false);
        const auto applyTone = [this] {
        setStyleSheet(StudioTheme::sheet(R"(
            QTreeWidget {background:@background@; color:@text@; border:0;}
            QTreeWidget::item {height:30px; padding:0 3px;}
            QTreeWidget::item:hover {color:white; border-bottom:1px solid #4EA1F3;}
            QHeaderView::section {background:@field@;color:@secondary@; border:0; padding:5px 3px;}
        )"));
        };
        applyTone();
        connect(qApp,&QApplication::paletteChanged,this,applyTone);
        connect(this,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem* row,int col){
            const QString track=(row->parent()?row->parent():row)->data(0,Identity).toString();
            const QString clip=row->parent()?row->data(0,Identity).toString():QString();
            const auto key=row->data(col,Action).toByteArray();
            if (!key.isEmpty()) {
                if (toggle) toggle(track,key,!row->data(col,Qt::UserRole+2).toBool());
            } else if (chooseSource) chooseSource(track,clip);
        });
    }
    void refresh(const QVariantList& sources,const QString& current,const QString& segment) {
        QSignalBlocker block(this);
        for(int i=0;i<sources.size();++i) {
            const auto track=sources[i].toMap();
            const auto id=track.value("id").toString();
            auto row=topLevelItem(i);
            if(!row) row=new QTreeWidgetItem(this);
            const bool changed=row->data(0,Identity).toString()!=id;
            const bool active=id==current;
            row->setData(0,Identity,id);
            row->setText(0,track.value("name").toString());
            row->setToolTip(0,tr("%1 · 整条录音，%2").arg(row->text(0),clock(track.value("duration").toDouble())));
            row->setForeground(0,active?QColor("#89E8C8"):StudioTheme::color("text"));
            row->setBackground(0,active?StudioTheme::color("audioBg"):StudioTheme::color("field"));
            flag(row,1,"mute",tr("静音"),track.value("mute").toBool());
            flag(row,2,"solo",tr("联合播放时独听"),track.value("solo").toBool());
            const auto links=track.value("associations").toList();
            for(int j=0;j<links.size();++j) {
                const auto link=links[j].toMap();
                auto child=row->child(j);
                if(!child) child=new QTreeWidgetItem(row);
                child->setFirstColumnSpanned(true);
                child->setData(0,Identity,link.value("id"));
                auto name=link.value("name").toString();
                const auto pass=tr("第 %1 遍").arg(link.value("occurrence",1).toInt());
                if(!name.contains(pass)) name=pass+" · "+name;
                if(link.value("stale").toBool()) name=tr("待核对 · ")+name;
                const bool selected=active&&!segment.isEmpty()&&link.value("id")==segment;
                child->setText(0,name);
                child->setForeground(0,selected?QColor("#A6D4FF"):StudioTheme::color("secondary"));
                child->setBackground(0,selected?StudioTheme::color("activeBg"):StudioTheme::color("background"));
                child->setToolTip(0,tr("%1 · %2 – %3").arg(name,clock(link.value("from").toDouble()),clock(link.value("until").toDouble())));
            }
            while(row->childCount()>links.size()) delete row->takeChild(row->childCount()-1);
            if(changed) row->setExpanded(true);
        }
        while(topLevelItemCount()>sources.size()) delete takeTopLevelItem(topLevelItemCount()-1);
    }
};
} // namespace Ms
