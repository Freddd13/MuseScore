// Included inside aiconnection.cpp's private namespace.
class ConnectionDialog : public QDialog {
  QLabel *status = nullptr, *connectionState = nullptr, *windowCaption = nullptr;
  QListWidget *windows = nullptr;
  QTreeWidget *sessions = nullptr;
  QPushButton *serviceToggle = nullptr, *endSession = nullptr, *useWindow = nullptr;
  QCheckBox *automatic = nullptr, *codexEnabled = nullptr;
  QToolButton *sessionMore = nullptr;
  QWidget *sessionDetails = nullptr;
  QToolButton *materialsMore = nullptr;
  QWidget *materialsDetails = nullptr;
  QLabel *engravingSkill = nullptr, *engravingLibrary = nullptr;
  QLabel *expressionSkill = nullptr, *expressionLibrary = nullptr;
  QPushButton *engravingHelp = nullptr, *expressionHelp = nullptr;
  QString engravingGuide, expressionGuide;
  QList<QPushButton *> operations;
  QJsonObject lastCodex;
  QLabel *versions = nullptr, *toolCheck = nullptr;
  QPushButton *configure = nullptr;
  QStringList liveVersions;
  QTimer refresh;
  bool busy = false;
  QString lastWindows;

  void openGuide(const QString &path, const QString &title) {
    if (!path.endsWith("/references/guide.md")) {
      QDesktopServices::openUrl(QUrl::fromLocalFile(path));
      return;
    }
    QFile guide(path);
    if (!guide.open(QIODevice::ReadOnly)) {
      status->setText(tr("请从完整程序包中恢复 %1。").arg(QDir::toNativeSeparators(path)));
      return;
    }
    auto window = new QDialog(this);
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->setWindowTitle(title);
    auto layout = new QVBoxLayout(window);
    auto text = new QTextBrowser(window);
    auto font = text->font();
    font.setPixelSize(qMax(14, text->fontMetrics().height()-2));
    text->setFont(font);
    text->setFrameShape(QFrame::NoFrame);
    text->document()->setDocumentMargin(14);
    text->setMarkdown(QString::fromUtf8(guide.readAll()));
    for (auto frame : text->document()->rootFrame()->childFrames()) {
      auto table = qobject_cast<QTextTable*>(frame);
      if (!table) continue;
      auto style = table->format();
      style.setBorder(0);
      style.setCellSpacing(1);
      style.setCellPadding(5);
      style.setWidth(QTextLength(QTextLength::PercentageLength, 100));
      table->setFormat(style);
    }
    layout->addWidget(text);
    window->resize(qMin(820, width() + 120), qMin(640, height() + 60));
    window->show();
  }

  void refreshMaterials() {
    const auto details = [](QLabel* label, const QString &text, const QString &path) {
      label->setText(text);
      label->setToolTip(QDir::toNativeSeparators(path));
    };
    const auto engraving = installedSkill("piano-engraving");
    const auto engravingVersion = skillVersion(engraving);
    const auto engravingManifest = findResearchFile("MCP_MUSESCORE_DIR", "mcp-musescore",
                                                    "docs/engraving/release_1_0_0_evidence.json");
    const auto libraryVersion = readJson(engravingManifest).value("version").toString();
    engravingGuide = findResearchFile("MCP_MUSESCORE_DIR", "mcp-musescore", "docs/ENGRAVING_SKILL.md");
    details(engravingSkill, engraving.isEmpty() ? tr("净书技能：Codex 用户目录中未找到")
      : engravingVersion.isEmpty() ? tr("净书技能：已找到，文件中未标版本")
                                    : tr("净书技能：%1").arg(engravingVersion), engraving);
    details(engravingLibrary, libraryVersion.isEmpty() ? tr("净书资料：未找到 1.0.0 发布记录")
                                                       : tr("净书资料：%1").arg(libraryVersion), engravingManifest);

    const QString release = "piano-expression-0.3.3";
    const QString relative = "output/releases/" + release + "/";
    const auto manifestPath = findResearchFile("PIANO_EXPRESSION_DIR", "music-explore", relative + "manifest.json");
    const auto manifest = readJson(manifestPath);
    const auto releaseDirectory = QFileInfo(manifestPath).dir();
    const auto guidePath = releaseDirectory.filePath("START_HERE.md");
    const bool hasRelease = manifest.value("version").toString() == release
      && matchesResearchFile(guidePath, manifest, "START_HERE.md")
      && matchesResearchFile(releaseDirectory.filePath("skill/SKILL.md"), manifest, "skill/SKILL.md");
    const auto expression = installedSkill("piano-midi-expression");
    const auto expressionVersion = skillVersion(expression);
    expressionGuide = hasRelease ? guidePath : QString();
    details(expressionSkill, expression.isEmpty() ? tr("力度技能：Codex 用户目录中未找到")
      : hasRelease && matchesResearchFile(expression, manifest, "skill/SKILL.md") ? tr("力度技能：与 0.3.3 发布内容一致")
      : hasRelease ? tr("力度技能：已安装版本 %1，与 0.3.3 的内容不同")
                     .arg(expressionVersion.isEmpty() ? tr("未知") : expressionVersion)
      : expressionVersion.isEmpty() ? tr("力度技能：已找到，文件中未标版本")
                                    : tr("力度技能：%1").arg(expressionVersion), expression);
    details(expressionLibrary, hasRelease ? tr("力度资料：%1").arg(release)
      : manifestPath.isEmpty() ? tr("力度资料：未找到 %1").arg(release)
                               : tr("力度资料：%1 的版本或校验值不符").arg(release), manifestPath);
    // The portable case studies travel with the selected MCP runtime.
    const auto portable = [&](const QString &name, const QString &subject, const QString &installed,
                              QLabel *skillLabel, QLabel *libraryLabel, QString &guide) {
      const QDir folder(QFileInfo(mcpProgram()).dir().filePath("skills/" + name));
      const auto skill = readableFile(folder.filePath("SKILL.md"));
      const auto example = readableFile(folder.filePath("references/guide.md"));
      if (skill.isEmpty() || example.isEmpty()) return;
      const auto version = skillVersion(skill);
      if (installed.isEmpty())
        details(skillLabel, tr("%1技能 · 配置 Codex 时安装随包版").arg(subject), skill);
      else if (!version.isEmpty() && skillVersion(installed) == version)
        details(skillLabel, tr("%1技能 · 已安装随包版 %2").arg(subject, version), installed);
      if (guide.isEmpty() || (!version.isEmpty() && skillVersion(installed) == version)) {
        guide = example;
        details(libraryLabel, tr("离线示例"), guide);
      }
    };
    portable("piano-engraving", tr("净书"), engraving, engravingSkill, engravingLibrary, engravingGuide);
    portable("piano-midi-expression", tr("力度"), expression, expressionSkill, expressionLibrary, expressionGuide);
    engravingHelp->setEnabled(!engravingGuide.isEmpty());
    expressionHelp->setEnabled(!expressionGuide.isEmpty());
  }

  void refreshService() {
    connectionState->setText(bridge ? bridge->status() : tr("AI 读谱连接已停止。点击“开启读谱连接”后可继续使用。"));
    serviceToggle->setText(bridge ? tr("停止读谱连接") : tr("开启读谱连接"));
    setComponentToolIcon(serviceToggle, bridge ? "stop" : "play");
  }
  void refreshWindows() {
    const auto files = QDir(stateDirectory()).entryList({"instance-*.json"}, QDir::Files);
    QJsonArray values;
    for (const auto &file : files) {
      auto value = readJson(QDir(stateDirectory()).filePath(file));
      if (!value.isEmpty() && alive(qint64(value.value("pid").toDouble()))) values.append(value);
    }
    const QString selected = readJson(QDir(stateDirectory()).filePath("selection.json")).value("id").toString();
    const QString key = QString::fromUtf8(QJsonDocument(values).toJson(QJsonDocument::Compact)) + selected;
    if (key == lastWindows) return;
    lastWindows = key;
    const QString browsing = windows->currentItem() ? windows->currentItem()->data(Qt::UserRole).toString() : selected;
    QSignalBlocker block(windows);
    windows->clear();
    for (const auto &item : values) {
      const auto value = item.toObject();
      const auto identity = value.value("identity").toObject();
      const QString kind = !identity.value("hasScore").toBool() ? QString()
          : identity.value("isMaster").toBool() ? tr("总谱") : tr("分谱：%1").arg(identity.value("partName").toString());
      const QString detail = tr("%1 · 进程%2 · %3").arg(identity.value("fileName").toString().isEmpty() ? tr("尚未保存文件") : identity.value("fileName").toString())
          .arg(value.value("pid").toInt()).arg(value.value("version").toString());
      auto row = new QListWidgetItem(value.value("score").toString() + (kind.isEmpty() ? QString() : " · " + kind)
          + (identity.value("modified").toBool() ? tr(" · 有修改") : QString())
          + (value.value("id").toString() == selected ? tr(" · 本次使用") : QString()) + "\n" + detail, windows);
      row->setData(Qt::UserRole, value.value("id").toString());
      row->setData(Qt::UserRole + 1, value.value("application").toString());
      row->setToolTip(tr("谱面标题：%1\n作品信息：%2\n文件：%3\n程序：%4")
          .arg(identity.value("visibleTitle").toString(), identity.value("workTitle").toString(),
               identity.value("filePath").toString(), value.value("application").toString()));
      if (value.value("id").toString() == browsing) windows->setCurrentItem(row);
    }
    if (windows->currentRow() < 0 && windows->count() == 1) windows->setCurrentRow(0);
    windows->setVisible(!values.isEmpty());
    windows->setFixedHeight(qBound(48, values.size() * (windows->fontMetrics().height() * 2 + 10) + 4, 108));
    windowCaption->setText(values.isEmpty() ? tr("读谱连接准备好后，这里会显示可用的乐谱窗口。") : tr("连接哪个程序窗口（读取该窗口当前标签页）"));
    updateOperations();
  }
  void updateOperations() {
    for (auto button : operations) button->setEnabled(!busy);
    codexEnabled->setEnabled(!busy && lastCodex.value("configured").toBool());
    const auto item = sessions->currentItem();
    endSession->setEnabled(!busy && item && !item->data(0, Qt::UserRole + 1).toBool());
    useWindow->setEnabled(!busy && windows->currentItem());
  }
  void setCodexState(const QJsonObject &value) {
    if (!value.isEmpty()) lastCodex = value;
    const auto command = lastCodex.value("program").toString();
    const auto application = lastCodex.value("application").toString();
    const auto configured = lastCodex.value("configured").toBool();
    const bool old = configured && QFileInfo(command) != QFileInfo(codexEntry());
    const bool otherApp = !application.isEmpty() && QFileInfo(application) != QFileInfo(QCoreApplication::applicationFilePath());
    const auto runtime = QFileInfo(mcpProgram()).dir().dirName();
    versions->setText(tr("MuseScore %1    随包 MCP %2    %3\n%4")
        .arg(KUMO_PERSONAL_VERSION, runtime, liveVersions.isEmpty() ? tr("等待 Codex 启动工具") : tr("活动会话 %1").arg(liveVersions.join("、")),
             !configured ? tr("首次使用请配置 Codex") : old ? tr("Codex 仍指向其它入口，请更新连接")
             : otherApp ? tr("工具已更新，当前配置读取另一安装目录的乐谱")
             : tr("Codex 已使用此目录的连接工具")));
    versions->setToolTip(command + "\n" + application);
    configure->setText(configured && (old || otherApp) ? tr("更新连接") : tr("配置 Codex"));
    QSignalBlocker block(codexEnabled);
    codexEnabled->setChecked(lastCodex.value("enabled").toBool());
    codexEnabled->setToolTip(lastCodex.value("configured").toBool()
      ? tr("控制 Codex 是否启动 MuseScore MCP。修改后在 Codex 重新连接；已打开的连接可在列表中单独结束。")
      : tr("先点击“配置 Codex”，再设置是否自动启动。"));
  }
  void updateSessions(const QJsonArray &values) {
    const auto current = sessions->currentItem();
    const auto token = current ? current->data(0, Qt::UserRole).toString() : QString();
    const int scroll = sessions->verticalScrollBar()->value();
    sessions->clear();
    for (const auto &item : values) {
      const auto value = item.toObject();
      const bool active = value.value("active").toInt() > 0;
      const QString version = value.value("version").toString().isEmpty() ? tr("待核对") : value.value("version").toString();
      const QString phase = !value.value("known").toBool() ? tr("活动记录待核对")
        : active ? tr("正在处理任务")
        : value.value("requests").toInt() > 0 ? tr("等待下一次请求") : tr("等待首次请求");
      const auto stamp = [](double seconds) { return QDateTime::fromMSecsSinceEpoch(qRound64(seconds * 1000)).toString("MM-dd HH:mm:ss"); };
      auto row = new QTreeWidgetItem(sessions, {tr("进程 %1").arg(value.value("pid").toInt()), version, stamp(value.value("started").toDouble()),
        value.value("lastRequest").toDouble() > 0 ? stamp(value.value("lastRequest").toDouble()) : tr("未记录"), phase});
      row->setToolTip(0, tr("MCP版本：%1\n程序：%2").arg(version, value.value("program").toString()));
      row->setData(0, Qt::UserRole, value.value("token").toString());
      row->setData(0, Qt::UserRole + 1, active);
      if (row->data(0, Qt::UserRole).toString() == token) sessions->setCurrentItem(row);
    }
    sessions->verticalScrollBar()->setValue(scroll);
    sessionMore->setText(tr("Codex 连接（%1）").arg(values.size()));
    sessions->setFixedHeight(qBound(72, sessions->header()->height() + (sessions->fontMetrics().height() + 8) * values.size() + 4, 168));
  }
  void run(const QString &mode, const QString &token = QString()) {
    if (busy) return;
    if (!QFileInfo::exists(mcpProgram())) {
      status->setText(tr("MCP 程序未找到，请安装完整程序包。\n%1").arg(mcpProgram()));
      setCodexState({}); return;
    }
    busy = true; updateOperations();
    status->setText(mode == "--sessions" ? tr("正在读取 Codex 连接…")
      : mode == "--register-codex" || mode == "--enable-codex" || mode == "--disable-codex" ? tr("正在保存 Codex 连接设置…")
      : mode == "--end-session" ? tr("正在结束所选连接…") : tr("正在检查程序与乐谱连接…"));
    auto process = new QProcess(this);
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("MCP_MUSESCORE_STATE_DIR", stateDirectory());
    process->setProcessEnvironment(environment);
#ifdef Q_OS_WIN
    process->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) { args->flags |= 0x08000000; });
#endif
    auto timer = new QTimer(process); timer->setSingleShot(true); timer->start(30000);
    connect(timer, &QTimer::timeout, process, [process] { process->setProperty("timedOut", true); process->kill(); });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
      if (error != QProcess::FailedToStart) return;
      busy = false; setCodexState({}); updateOperations();
      status->setText(tr("MCP 程序无法启动：%1").arg(process->errorString())); process->deleteLater();
    });
    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
      [this, process, mode](int, QProcess::ExitStatus) {
        busy = false;
        const auto result = QJsonDocument::fromJson(process->readAllStandardOutput()).object();
        if (result.contains("runningVersions")) {
          liveVersions.clear();
          for (const auto &v : result.value("runningVersions").toArray()) liveVersions.append(v.toString());
        }
        if (result.contains("codex")) setCodexState(result.value("codex").toObject());
        if (result.contains("sessions")) updateSessions(result.value("sessions").toArray());
        if (mode == "--diagnose") {
          const auto tools = result.value("tools").toArray();
          QStringList available;
          if (tools.contains("get_score_image")) available << tr("原生谱图");
          if (tools.contains("propose_velocity_adjustment")) available << tr("力度建议");
          if (tools.contains("read_engraving_layout") && tools.contains("compare_engraving_option")
              && tools.contains("save_engraving_copy")) available << tr("雕版对比与副本");
          toolCheck->setText(tools.isEmpty() ? QString() : tr("随包可用 %1 项工具    %2").arg(tools.size()).arg(available.join(" · ")));
          toolCheck->setVisible(!tools.isEmpty());
        }
        if (result.value("ok").toBool()) {
          if (mode == "--sessions") status->setText(result.value("message").toString(tr("已读取连接。结束所选项会断开该 Codex 会话的 MuseScore 工具。")));
          else status->setText(result.value("message").toString(tr("连接成功。Codex 可以读取当前乐谱。")));
        } else {
          setCodexState({});
          status->setText(result.value("error").toString(process->property("timedOut").toBool()
            ? tr("操作超时，请重试。") : tr("MCP 检查未完成，请确认程序包完整后重试。")));
        }
        if (mode == "--register-codex" || mode == "--diagnose")
          refreshMaterials();
        for (const auto item : result.value("skills").toArray()) {
          const auto skill = item.toObject();
          const auto error = skill.value("configureError").toString().isEmpty()
            ? skill.value("packageError").toString() : skill.value("configureError").toString();
          if (!error.isEmpty())
            status->setText(status->text() + "\n" + skill.value("label").toString() + " · " + error);
        }
        updateOperations(); refreshWindows(); refreshService(); process->deleteLater();
      });
    const auto item = windows->currentItem();
    const QString target = item ? item->data(Qt::UserRole + 1).toString() : QCoreApplication::applicationFilePath();
    QStringList args{mode}; if (!token.isEmpty()) args << token;
    args << "--application" << target; process->start(mcpProgram(), args);
  }
  void showEvent(QShowEvent *event) override {
    QDialog::showEvent(event); refreshWindows(); refreshService(); refreshMaterials(); refresh.start();
    QTimer::singleShot(0, this, [this] { if (isVisible() && !busy) run("--sessions"); });
  }
  void hideEvent(QHideEvent *event) override {
    refresh.stop(); QDialog::hideEvent(event);
  }
public:
  explicit ConnectionDialog(QWidget *parent) : QDialog(parent) {
    setWindowTitle(tr("AI 连接")); setObjectName("kumoAIConnection"); setModal(false); resize(680, 520);
    auto outer = new QVBoxLayout(this);
    auto scroll = new QScrollArea; scroll->setWidgetResizable(true); scroll->setFrameShape(QFrame::NoFrame); scroll->setObjectName("aiConnectionScroll");
    outer->addWidget(scroll, 1); auto page = new QWidget; scroll->setWidget(page); auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 4, 0); layout->setSpacing(8);
    versions = new QLabel(tr("正在读取连接版本…")); versions->setObjectName("aiVersionSummary");
    versions->setWordWrap(true); layout->addWidget(versions);
    toolCheck = new QLabel; toolCheck->setWordWrap(true); toolCheck->hide(); layout->addWidget(toolCheck);
    connectionState = new QLabel; connectionState->setObjectName("aiReadServiceStatus"); connectionState->setWordWrap(true); layout->addWidget(connectionState);
    auto row = new QHBoxLayout; layout->addLayout(row);
    serviceToggle = new QPushButton; serviceToggle->setObjectName("aiReadServiceToggle"); row->addWidget(serviceToggle);
    automatic = new QCheckBox(tr("启动软件时自动开启")); automatic->setObjectName("aiReadAutostart");
    automatic->setChecked(QSettings().value("workflow/aiAutostart", true).toBool()); row->addWidget(automatic); row->addStretch();
    connect(automatic, &QCheckBox::toggled, this, [](bool checked) { QSettings().setValue("workflow/aiAutostart", checked); });
    connect(serviceToggle, &QPushButton::clicked, this, [this] {
      const bool enable = !bridge; QSettings().setValue("workflow/aiEnabled", enable);
      if (enable) initializeBuiltinAI(); else shutdownBuiltinAI();
      lastWindows.clear(); refreshWindows(); refreshService();
      status->setText(enable ? tr("读谱连接已开启。") : tr("读谱连接已停止。Codex 的现有进程可在下方单独结束。"));
      QTimer::singleShot(250, this, [this] { refreshWindows(); });
    });
    windowCaption = new QLabel(tr("使用哪份乐谱")); windowCaption->setWordWrap(true); layout->addWidget(windowCaption);
    windows = new QListWidget; windows->setObjectName("aiConnectionWindows"); windows->setMinimumHeight(52); windows->setMaximumHeight(88); layout->addWidget(windows);
    row = new QHBoxLayout; layout->addLayout(row);
    auto use = useWindow = new QPushButton(tr("使用选中的窗口")); use->setObjectName("aiUseWindow"); setComponentToolIcon(use, "panel"); row->addWidget(use); row->addStretch();
    connect(windows, &QListWidget::itemSelectionChanged, this, [this] { updateOperations(); });
    connect(use, &QPushButton::clicked, this, [this] {
      auto item = windows->currentItem(); if (!item) return;
      if (saveJson(QDir(stateDirectory()).filePath("selection.json"), {{"id", item->data(Qt::UserRole).toString()}})) {
        status->setText(tr("已选择：%1。Codex 跟随该窗口的当前乐谱标签页。").arg(item->text().section('\n', 0, 0)));
        refreshWindows();
      }
    });
    row = new QHBoxLayout; layout->addLayout(row);
    configure = new QPushButton(tr("配置 Codex")); setComponentToolIcon(configure, "settings"); configure->setObjectName("aiConfigureCodex"); row->addWidget(configure);
    auto check = new QPushButton(tr("检查连接和工具")); setComponentToolIcon(check, "refresh"); check->setObjectName("aiCheckConnection"); row->addWidget(check);
    auto copy = new QPushButton(tr("复制配置")); setComponentToolIcon(copy, "copy"); row->addWidget(copy); row->addStretch();
    connect(configure, &QPushButton::clicked, this, [this] {
      refreshMaterials(); run("--register-codex");
    });
    connect(check, &QPushButton::clicked, this, [this] {
      refreshMaterials(); run("--diagnose");
    });
    connect(copy, &QPushButton::clicked, this, [this] {
      const auto item = windows->currentItem();
      const auto target = item ? item->data(Qt::UserRole + 1).toString() : QCoreApplication::applicationFilePath();
      const auto args = QString::fromUtf8(QJsonDocument(QJsonArray{"--stdio", "--application", target}).toJson(QJsonDocument::Compact));
      QApplication::clipboard()->setText("[mcp_servers.musescore]\ncommand = " + quoted(codexEntry()) + "\nargs = " + args + "\nenabled = true\nstartup_timeout_sec = 20\ntool_timeout_sec = 60\n");
      status->setText(tr("已复制。在 Codex 配置文件中加入这段内容，再重新连接。"));
    });
    codexEnabled = new QCheckBox(tr("允许 Codex 启动 MuseScore MCP")); codexEnabled->setObjectName("aiCodexEnabled"); codexEnabled->setEnabled(false); layout->addWidget(codexEnabled);
    connect(codexEnabled, &QCheckBox::clicked, this, [this](bool checked) { run(checked ? "--enable-codex" : "--disable-codex"); });
    row = new QHBoxLayout; layout->addLayout(row);
    materialsMore = new QToolButton; materialsMore->setText(tr("钢琴净书与力度资料")); materialsMore->setCheckable(true);
    materialsMore->setObjectName("aiMaterialsToggle"); materialsMore->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    materialsMore->setArrowType(Qt::RightArrow); row->addWidget(materialsMore); row->addStretch();
    materialsDetails = new QWidget; layout->addWidget(materialsDetails);
    auto materials = new QGridLayout(materialsDetails); materials->setContentsMargins(4, 0, 0, 0);
    materials->setHorizontalSpacing(12);
    materials->setColumnStretch(0, 3);
    materials->setColumnStretch(1, 2);
    auto materialLabel = [materials](const char* name, int line, int column) {
      auto label = new QLabel; label->setObjectName(name); label->setWordWrap(true);
      label->setTextFormat(Qt::PlainText); materials->addWidget(label, line, column); return label;
    };
    engravingSkill = materialLabel("aiEngravingSkill", 0, 0); engravingLibrary = materialLabel("aiEngravingLibrary", 0, 1);
    expressionSkill = materialLabel("aiExpressionSkill", 1, 0); expressionLibrary = materialLabel("aiExpressionLibrary", 1, 1);
    engravingHelp = new QPushButton(tr("打开净书使用说明")); materials->addWidget(engravingHelp, 0, 2);
    expressionHelp = new QPushButton(tr("打开力度示例说明")); materials->addWidget(expressionHelp, 1, 2);
    engravingHelp->setObjectName("aiOpenEngravingGuide");
    expressionHelp->setObjectName("aiOpenExpressionGuide");
    connect(engravingHelp, &QPushButton::clicked, this, [this] { openGuide(engravingGuide, tr("钢琴谱的阅读顺序")); });
    connect(expressionHelp, &QPushButton::clicked, this, [this] { openGuide(expressionGuide, tr("乐句与声部平衡")); });
    connect(materialsMore, &QToolButton::toggled, this, [this, scroll](bool visible) {
      materialsDetails->setVisible(visible); materialsMore->setArrowType(visible ? Qt::DownArrow : Qt::RightArrow);
      if (visible)
        QTimer::singleShot(0, this, [this, scroll] { scroll->ensureWidgetVisible(expressionHelp, 4, 8); });
    });
    materialsDetails->hide(); refreshMaterials();
    row = new QHBoxLayout; layout->addLayout(row);
    sessionMore = new QToolButton; sessionMore->setObjectName("aiSessionDetailsToggle"); sessionMore->setText(tr("Codex 连接")); sessionMore->setCheckable(true);
    sessionMore->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); row->addWidget(sessionMore);
    auto reload = new QPushButton(tr("刷新连接列表")); reload->setObjectName("aiRefreshSessions"); setComponentToolIcon(reload, "refresh"); row->addWidget(reload); row->addStretch();
    sessionDetails = new QWidget; auto details = new QVBoxLayout(sessionDetails); details->setContentsMargins(0, 0, 0, 0); layout->addWidget(sessionDetails);
    sessions = new QTreeWidget; sessions->setObjectName("aiMcpSessions"); sessions->setRootIsDecorated(false); sessions->setHeaderLabels({tr("连接"), tr("MCP版本"), tr("启动时间"), tr("最近请求"), tr("状态")});
    sessions->setFixedHeight(72); sessions->header()->setSectionResizeMode(QHeaderView::ResizeToContents); sessions->header()->setStretchLastSection(true); details->addWidget(sessions);
    row = new QHBoxLayout; details->addLayout(row);
    endSession = new QPushButton(tr("结束所选连接")); endSession->setObjectName("aiEndSession"); setComponentToolIcon(endSession, "stop"); row->addWidget(endSession); row->addStretch();
    connect(sessions, &QTreeWidget::itemSelectionChanged, this, [this] { updateOperations(); });
    connect(endSession, &QPushButton::clicked, this, [this] { if (const auto item = sessions->currentItem()) run("--end-session", item->data(0, Qt::UserRole).toString()); });
    connect(reload, &QPushButton::clicked, this, [this] { run("--sessions"); });
    connect(sessionMore, &QToolButton::toggled, this, [this](bool checked) {
      sessionDetails->setVisible(checked); sessionMore->setArrowType(checked ? Qt::DownArrow : Qt::RightArrow); QSettings().setValue("workflow/aiShowProcesses", checked);
    });
    sessionMore->setChecked(QSettings().value("workflow/aiShowProcesses", false).toBool());
    sessionDetails->setVisible(sessionMore->isChecked()); sessionMore->setArrowType(sessionMore->isChecked() ? Qt::DownArrow : Qt::RightArrow);
    auto note = new QLabel(tr("每个 Codex 会话可有自己的 MCP 进程。关闭自动启动后，在 Codex 重新连接使设置生效；已打开的连接可逐个结束。")); note->setWordWrap(true); layout->addWidget(note);
    auto path = new QLabel(QCoreApplication::applicationFilePath()); path->setTextInteractionFlags(Qt::TextSelectableByMouse); path->setWordWrap(true); layout->addWidget(path); layout->addStretch();
    status = new QLabel(tr("首次使用请点击“配置 Codex”，再到 Codex 重新连接。")); status->setObjectName("aiConnectionStatus"); status->setWordWrap(true); status->setTextInteractionFlags(Qt::TextSelectableByMouse); outer->addWidget(status);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Help | QDialogButtonBox::Close); outer->addWidget(buttons);
    buttons->button(QDialogButtonBox::Close)->setText(tr("关闭"));
    buttons->button(QDialogButtonBox::Help)->setText(tr("帮助"));
    connect(buttons, &QDialogButtonBox::helpRequested, this, [] { showPersonalGuide("docs/AI_IMAGES_141_GUIDE.md"); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    operations = {configure, check, copy, use, reload, serviceToggle}; updateOperations(); refreshService();
    refresh.setInterval(1500);
    connect(&refresh, &QTimer::timeout, this, [this] { refreshWindows(); refreshService(); });
  }
};
