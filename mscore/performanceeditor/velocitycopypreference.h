// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "libmscore/pastevelocity.h"
#include <QComboBox>
#include <QLabel>
#include <QSignalBlocker>
namespace Ms { namespace PasteVelocity {
inline void refresh(QComboBox* box, bool reset = false)
      {
      const QSignalBlocker quiet(box);
      box->setCurrentIndex(reset ? 0 : int(policy()));
      }
inline QComboBox* createBox(QWidget* parent)
      {
      auto box = new QComboBox(parent);
      box->setObjectName("copyVelocityPolicy");
      box->setAccessibleName(QObject::tr("复制粘贴保留音符力度"));
      box->addItems({QObject::tr("保持实际力度"), QObject::tr("保留相对记号偏移"), QObject::tr("不复制力度")});
      const QStringList help {
            QObject::tr("手动调整过的音保持原响度。普通音跟随粘贴处的力度记号。"),
            QObject::tr("相对值照原比例跟随新记号，固定值保持不变。"),
            QObject::tr("清除逐音调整，让粘贴的音跟随当地力度记号。")
            };
      for (int i = 0; i < help.size(); ++i)
            box->setItemData(i, help[i], Qt::ToolTipRole);
      QObject::connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), box,
                       [box](int i) { box->setToolTip(box->itemData(i, Qt::ToolTipRole).toString()); });
      refresh(box);
      box->setToolTip(help.at(box->currentIndex()));
      return box;
      }
inline void commit(QComboBox* box) { QSettings().setValue(setting(), box->currentIndex()); }
} }
