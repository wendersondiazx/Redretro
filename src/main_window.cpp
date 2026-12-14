// Main window: home, library, per-game profiles, controller lab and settings.
#include "main_window.h"
#include "controller_art.h"
#include "game_toast.h"
#include <QtWidgets>
#include <QtConcurrent/QtConcurrentRun>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QProcess>
#include <Xinput.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>

static QString qs(const std::wstring& s) {
    return QString::fromStdWString(s);
}
static QString keyFor(const QString& s) {
    return QDir::fromNativeSeparators(s).toLower();
}
static QLabel* label(const QString& s, int size = 13, const char* color = "#EEEAF0", bool bold = false) {
    auto* l = new QLabel(s);
    l->setTextFormat(Qt::PlainText);
    l->setWordWrap(true);
    l->setStyleSheet(QString("color:%1;font-size:%2px;font-weight:%3;").arg(color).arg(size).arg(bold ? 700 : 400));
    return l;
}
static QFrame* panel(const char* name = "Panel") {
    auto* f = new QFrame;
    f->setObjectName(name);
    return f;
}
static QVBoxLayout* column(QWidget* w, int margin = 22) {
    auto* l = new QVBoxLayout(w);
    l->setContentsMargins(margin, margin, margin, margin);
    l->setSpacing(16);
    return l;
}
static QPushButton* action(const QString& s, bool primary = false) {
    auto* b = new QPushButton(s);
    b->setCursor(Qt::PointingHandCursor);
    b->setProperty("primary", primary);
    b->setMinimumHeight(40);
    return b;
}
static QScrollArea* scroller(QWidget* w) {
    auto* s = new QScrollArea;
    s->setWidgetResizable(true);
    s->setFrameShape(QFrame::NoFrame);
    s->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    s->setWidget(w);
    return s;
}
class StickScope final : public QWidget {
public:
    float x = 0, y = 0;
    int dead = 10;
    explicit StickScope(QWidget* p = nullptr) : QWidget(p) {
        setMinimumSize(110, 110);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPointF c(width() / 2., height() / 2.);
        qreal r = std::min(width(), height()) * .39;
        p.setPen(QPen(QColor("#3C3543"), 1));
        p.setBrush(QColor("#101017"));
        p.drawEllipse(c, r, r);
        p.drawLine(c - QPointF(r, 0), c + QPointF(r, 0));
        p.drawLine(c - QPointF(0, r), c + QPointF(0, r));
        p.setBrush(QColor(255, 65, 91, 25));
        p.setPen(QPen(QColor("#794052"), 1, Qt::DashLine));
        p.drawEllipse(c, r * dead / 100., r * dead / 100.);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#FF4263"));
        p.drawEllipse(c + QPointF(x * r, -y * r), 5, 5);
    }
};
QString MainWindow::t(const char* pt, const char* en) const {
    return QString::fromUtf8(english_ ? en : pt);
}
bool HotkeyFilter::nativeEventFilter(const QByteArray&, void* msg, qintptr* result) {
    auto* m = static_cast<MSG*>(msg);
    if (m->message == WM_HOTKEY && m->wParam == 1 && owner) {
        owner->openGameEditor();
        if (result) *result = 0;
        return true;
    }
    return false;
}
MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setObjectName("RedretroWindow");
    setWindowTitle("Redretro 26.12.0");
    setWindowIcon(QIcon(":/art/app-icon.png"));
    QSettings s;
    english_ = s.value("english", false).toBool();
    for (auto& f : s.value("favorites").toStringList()) favorites_.insert(f);
    for (auto& path : s.value("manualGames").toStringList()) {
        QFileInfo f(path);
        if (f.isFile()) games_.insert(keyFor(path), {0, f.completeBaseName().toStdWString(), path.toStdWString()});
    }
    popup_ = new GameToast(this);
    buildUi();
    BOOL dark = TRUE;
    DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()), 20, &dark, sizeof(dark));
    COLORREF caption = RGB(15, 15, 21);
    DwmSetWindowAttribute(reinterpret_cast<HWND>(winId()), 35, &caption, sizeof(caption));
    tray_ = new QSystemTrayIcon(windowIcon(), this);
    tray_->setToolTip("Redretro 26.12.0");
    auto* menu = new QMenu(this);
    menu->addAction(t("Abrir Redretro", "Open Redretro"), this, &MainWindow::showFromTray);
    menu->addAction(t("Biblioteca", "Library"), this, [this] {
        showFromTray();
        navigate(1);
    });
    menu->addSeparator();
    menu->addAction(t("Sair", "Quit"), this, [this] {
        if (!leaveProfile()) return;
        quitting_ = true;
        qApp->quit();
    });
    tray_->setContextMenu(menu);
    tray_->show();
    connect(tray_, &QSystemTrayIcon::activated, this, [this](auto why) {
        if (why == QSystemTrayIcon::Trigger || why == QSystemTrayIcon::DoubleClick) showFromTray();
    });
    hotkey_.owner = this;
    qApp->installNativeEventFilter(&hotkey_);
    hotkeyRegistered_ = RegisterHotKey(nullptr, 1, MOD_SHIFT | MOD_NOREPEAT, 'R');
    hotkeyStatus_->setText(hotkeyRegistered_
                               ? t("SHIFT + R  •  Ativo", "SHIFT + R  •  Active")
                               : t("SHIFT + R  •  Em uso por outro app", "SHIFT + R  •  Used by another app"));
    connect(&deviceTimer_, &QTimer::timeout, this, &MainWindow::refreshDevices);
    deviceTimer_.start(2000);
    connect(&inputTimer_, &QTimer::timeout, this, &MainWindow::pollInput);
    inputTimer_.start(33);
    connect(&foregroundTimer_, &QTimer::timeout, this, &MainWindow::refreshForeground);
    foregroundTimer_.start(1200);
    noticeTimer_.setSingleShot(true);
    connect(&noticeTimer_, &QTimer::timeout, this, [this] { notice_->clear(); });
    connect(&scan_, &QFutureWatcher<std::vector<GameInfo>>::finished, this, [this] {
        const auto found = scan_.result();
        QHash<QString, GameInfo> next;
        for (auto it = games_.cbegin(); it != games_.cend(); ++it)
            if (it->source == L"Manual") next.insert(it.key(), it.value());
        for (const auto& g : found) next.insert(keyFor(qs(g.executable)), g);
        games_ = next;
        rebuildLibrary();
        scanButton_->setEnabled(true);
        scanButton_->setText(t("Atualizar lojas", "Refresh stores"));
        notify(t("Bibliotecas atualizadas.", "Libraries refreshed."));
    });
    rebuildLibrary();
    refreshDevices();
    refreshDriver();
    if (virtualPad_->isChecked()) setVirtualPad(true);
    navigate(0);
    scanGames();
}
MainWindow::~MainWindow() {
    feeder_.stop(); // unplugs the virtual pad before the physical pads are silenced
    qApp->removeNativeEventFilter(&hotkey_);
    if (hotkeyRegistered_) UnregisterHotKey(nullptr, 1);
    for (DWORD i = 0; i < 4; ++i) {
        XINPUT_VIBRATION v{};
        XInputSetState(i, &v);
    }
    for (const auto& p : pads_)
        if (p.playstation) rumble_pad(p.id, 0);
    scan_.waitForFinished();
}
void MainWindow::buildUi() {
    setStyleSheet(R"(
QMainWindow,QWidget#Root,QStackedWidget,QScrollArea,QScrollArea>QWidget>QWidget{background:#0D0E14;color:#EEEAF0;font-family:'Segoe UI';font-size:13px;}
QWidget#Sidebar{background:#111219;border-right:1px solid #272630;}
QFrame#Panel{background:#171820;border:1px solid #2B2B36;border-radius:16px;}
QFrame#Hero{background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #461C2B,stop:.5 #261924,stop:1 #171820);border:1px solid #723044;border-radius:20px;}
QLabel{background:transparent;color:#EEEAF0;}
QPushButton{background:#25252F;color:#E8E5ED;border:1px solid #3B3947;border-radius:9px;padding:9px 16px;font-size:12px;font-weight:600;}
QPushButton:hover{background:#33313E;border-color:#8A4A60;}QPushButton:pressed{background:#422636;}
QPushButton[primary="true"]{background:#F03657;border-color:#F03657;color:white;}QPushButton[primary="true"]:hover{background:#FF5672;}
QPushButton[nav="true"]{text-align:left;background:transparent;border:1px solid transparent;color:#9D9BAE;padding:14px;font-size:13px;}
QPushButton[nav="true"]:checked{background:#38212D;border:1px solid #6D3149;color:#FF9CB0;}
QPushButton:disabled{color:#696675;background:#202029;border-color:#292832;}
QLineEdit,QComboBox,QSpinBox{background:#11121A;border:1px solid #3B3948;border-radius:8px;color:#EDE9F0;padding:10px;selection-background-color:#733247;}
QComboBox::drop-down{border:0;width:22px;}QComboBox QAbstractItemView{background:#24232E;color:white;selection-background-color:#74374D;}
QListWidget,QTableWidget{background:#14151D;border:1px solid #292B36;border-radius:12px;color:#F0EBF2;outline:0;alternate-background-color:#191A23;}
QListWidget::item{padding:17px 18px;border-bottom:1px solid #282832;}QListWidget::item:selected{background:#412433;color:#FFD4DF;}QListWidget::item:hover{background:#27232E;}
QHeaderView::section{background:#22222D;color:#B9B4C9;border:0;padding:12px;text-align:left;}
QTableWidget::item{padding:12px;border:0;}QCheckBox{color:#D8D2E2;spacing:10px;padding:4px;}QCheckBox::indicator{width:18px;height:18px;border:1px solid #5D5368;border-radius:5px;background:#15151D;}QCheckBox::indicator:checked{background:#F03657;border-color:#FF8298;}
QProgressBar{background:#242330;border:0;border-radius:5px;min-height:10px;color:#D7CBDC;text-align:center;}QProgressBar::chunk{background:#F44365;border-radius:5px;}
QSlider::groove:horizontal{height:5px;background:#34303E;border-radius:2px;}QSlider::sub-page:horizontal{background:#F44365;}QSlider::handle:horizontal{background:#FFF0F4;width:15px;margin:-5px 0;border-radius:7px;}
QScrollBar:vertical{background:transparent;width:7px;}QScrollBar::handle:vertical{background:#534354;min-height:30px;border-radius:3px;}QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}
QToolTip{background:#302635;color:#FFF0F6;border:1px solid #664357;padding:7px;}
)");
    auto* root = new QWidget;
    root->setObjectName("Root");
    setCentralWidget(root);
    auto* row = new QHBoxLayout(root);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    sidebar_ = new QWidget;
    sidebar_->setObjectName("Sidebar");
    sidebar_->setFixedWidth(220);
    auto* side = column(sidebar_, 18);
    auto* brand = new QHBoxLayout;
    auto* logo = new QLabel;
    logo->setPixmap(QPixmap(":/art/app-icon.png").scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    brand->addWidget(logo);
    brand->addWidget(label("REDRETRO", 21, "#FF4868", true));
    side->addLayout(brand);
    side->addWidget(label("CONTROLLER STUDIO   /   26.12.0", 9, "#787589", true));
    side->addSpacing(24);
    const QStringList names = {t("Início", "Home"), t("Biblioteca", "Library"), t("Perfis", "Profiles"),
                               t("Controles", "Controllers"), t("Ajustes", "Settings")};
    for (int i = 0; i < names.size(); ++i) {
        auto* b = action(QString("%1     %2").arg(i + 1, 2, 10, QChar('0')).arg(names[i]));
        b->setObjectName(QString("nav%1").arg(i));
        b->setProperty("nav", true);
        b->setCheckable(true);
        connect(b, &QPushButton::clicked, this, [this, i] { navigate(i); });
        side->addWidget(b);
        nav_.push_back(b);
    }
    side->addStretch();
    auto* tip = panel();
    auto* tl = column(tip, 14);
    tl->addWidget(label(t("SEU JOGO. SEU CONTROLE.", "YOUR GAME. YOUR CONTROL."), 10, "#E99BAC", true));
    hotkeyStatus_ = label("SHIFT + R", 13, "#F8D2DE", true);
    tl->addWidget(hotkeyStatus_);
    tl->addWidget(label(t("Abra os perfis durante o jogo.", "Open profiles while playing."), 11, "#9990A5"));
    side->addWidget(tip);
    side->addWidget(label("WENDERSON DIAS", 10, "#83788F", true));
    row->addWidget(sidebar_);
    auto* body = new QWidget;
    auto* col = column(body, 28);
    auto* header = new QHBoxLayout;
    auto* titles = new QVBoxLayout;
    titles->setSpacing(6);
    pageTitle_ = label("", 29, "#FAF3F8", true);
    pageHint_ = label("", 12, "#9892A9");
    titles->addWidget(pageTitle_);
    titles->addWidget(pageHint_);
    header->addLayout(titles, 1);
    auto* lang = action(english_ ? "EN / PT" : "PT / EN");
    connect(lang, &QPushButton::clicked, this, [this] {
        if (!leaveProfile()) return;
        QSettings().setValue("english", !english_);
        notify(t("Idioma salvo. Reabra o Redretro para aplicar.", "Language saved. Reopen Redretro to apply."));
    });
    header->addWidget(lang);
    col->addLayout(header);
    pages_ = new QStackedWidget;
    pages_->setObjectName("pages");
    pages_->addWidget(scroller(dashboardPage()));
    pages_->addWidget(scroller(libraryPage()));
    pages_->addWidget(scroller(profilesPage()));
    pages_->addWidget(scroller(controllersPage()));
    pages_->addWidget(scroller(settingsPage()));
    col->addWidget(pages_, 1);
    notice_ = label("", 11, "#F6A1B6");
    notice_->setMinimumHeight(22);
    col->addWidget(notice_);
    row->addWidget(body, 1);
}
QWidget* MainWindow::dashboardPage() {
    auto* w = new QWidget;
    auto* l = column(w, 0);
    auto* metrics = new QHBoxLayout;
    const QStringList heads = {t("NA SUA BIBLIOTECA", "IN YOUR LIBRARY"), t("DISPOSITIVOS", "DEVICES"),
                               t("JOGO EM FOCO", "FOREGROUND GAME")};
    QLabel** values[] = {&gameCount_, &deviceCount_, &session_};
    for (int i = 0; i < 3; ++i) {
        auto* c = panel();
        auto* cl = column(c, 18);
        cl->addWidget(label(heads[i], 10, "#A69AAE", true));
        *values[i] = label(i < 2 ? "0" : t("Nenhum jogo", "No game"), i < 2 ? 28 : 18, "#FFF1F6", true);
        cl->addWidget(*values[i]);
        metrics->addWidget(c, 1);
    }
    l->addLayout(metrics);
    auto* hero = panel("Hero");
    auto* hr = new QHBoxLayout(hero);
    hr->setContentsMargins(28, 28, 20, 24);
    auto* copy = new QVBoxLayout;
    copy->addWidget(label("REDRETRO / PLAY YOUR WAY", 10, "#FF98AF", true));
    copy->addWidget(label(t("Seu próximo jogo.\nDo seu jeito.", "Your next game.\nYour way."), 34, "#FFF1F7", true));
    copy->addWidget(label(t("Uma biblioteca. Seus controles.\nTudo pronto para a próxima sessão.",
                            "One library. Your controllers.\nReady for your next session."),
                          14, "#C5ADBD"));
    auto* b = action(t("Explorar biblioteca  →", "Explore library  →"), true);
    connect(b, &QPushButton::clicked, this, [this] { navigate(1); });
    copy->addWidget(b, 0, Qt::AlignLeft);
    copy->addStretch();
    hr->addLayout(copy, 1);
    homeArt_ = new ControllerArt;
    homeArt_->setMinimumSize(280, 240);
    hr->addWidget(homeArt_, 1);
    l->addWidget(hero);
    auto* bottom = new QHBoxLayout;
    auto* rec = panel();
    auto* rl = column(rec);
    rl->addWidget(label(t("SUA PRÓXIMA SESSÃO", "YOUR NEXT SESSION"), 11, "#BEB1C8", true));
    recent_ = new QListWidget;
    recent_->setObjectName("recentGames");
    recent_->setMinimumHeight(150);
    recent_->setMaximumHeight(225);
    connect(recent_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        selectGame(item->data(Qt::UserRole).toString());
        navigate(1);
    });
    rl->addWidget(recent_);
    bottom->addWidget(rec, 3);
    auto* quick = panel();
    auto* ql = column(quick);
    ql->addWidget(label(t("SEU CONTROLE", "YOUR CONTROLLER"), 11, "#BEB1C8", true));
    homeDevice_ = label("", 17, "#FFB3C5", true);
    ql->addWidget(homeDevice_);
    ql->addWidget(label(t("Veja botões, gatilhos e analógicos ao vivo.", "See buttons, triggers and sticks live."), 12,
                        "#9C92AB"));
    auto* devices = action(t("Abrir laboratório  →", "Open input lab  →"));
    connect(devices, &QPushButton::clicked, this, [this] { navigate(3); });
    ql->addWidget(devices);
    ql->addStretch();
    bottom->addWidget(quick, 2);
    l->addLayout(bottom);
    l->addStretch();
    return w;
}
QWidget* MainWindow::libraryPage() {
    auto* w = new QWidget;
    auto* l = column(w, 0);
    auto* tools = new QHBoxLayout;
    search_ = new QLineEdit;
    search_->setPlaceholderText(t("Buscar pelo nome do jogo…", "Search games…"));
    search_->setObjectName("gameSearch");
    tools->addWidget(search_, 1);
    storeFilter_ = new QComboBox;
    storeFilter_->addItems(
        {t("Todas as lojas", "All stores"), "Steam", "Epic", t("Adicionados", "Added"), t("Favoritos", "Favorites")});
    tools->addWidget(storeFilter_);
    scanButton_ = action(t("Atualizar lojas", "Refresh stores"));
    connect(scanButton_, &QPushButton::clicked, this, &MainWindow::scanGames);
    tools->addWidget(scanButton_);
    auto* add = action(t("+ Adicionar jogo", "+ Add game"), true);
    connect(add, &QPushButton::clicked, this, &MainWindow::addGame);
    tools->addWidget(add);
    l->addLayout(tools);
    connect(search_, &QLineEdit::textChanged, this, &MainWindow::rebuildLibrary);
    connect(storeFilter_, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::rebuildLibrary);
    auto* columns = new QHBoxLayout;
    library_ = new QListWidget;
    library_->setObjectName("gameLibrary");
    library_->setMinimumHeight(390);
    connect(library_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if (item) selectGame(item->data(Qt::UserRole).toString());
    });
    connect(library_, &QListWidget::itemDoubleClicked, this, [this] { launchGame(); });
    columns->addWidget(library_, 3);
    auto* details = panel();
    details->setMinimumWidth(250);
    details->setMaximumWidth(390);
    auto* dl = column(details);
    dl->addWidget(label("GAME HUB", 10, "#F7819D", true));
    selectedTitle_ = label(t("Escolha seu jogo", "Choose your game"), 25, "#FFF0F6", true);
    dl->addWidget(selectedTitle_);
    selectedInfo_ =
        label(t("Selecione um título na biblioteca para começar.", "Select a title from your library to begin."), 12,
              "#B2A5BF");
    selectedInfo_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dl->addWidget(selectedInfo_);
    launch_ = action(t("▶  Iniciar jogo", "▶  Play game"), true);
    launch_->setObjectName("launchGame");
    connect(launch_, &QPushButton::clicked, this, &MainWindow::launchGame);
    dl->addWidget(launch_);
    auto* profile = action(t("Editar perfil  →", "Edit profile  →"));
    connect(profile, &QPushButton::clicked, this, [this] {
        if (selected_.isEmpty()) return;
        profileGame_->setCurrentIndex(profileGame_->findData(selected_));
        navigate(2);
    });
    dl->addWidget(profile);
    favorite_ = action(t("☆  Favoritar", "☆  Favorite"));
    connect(favorite_, &QPushButton::clicked, this, [this] {
        if (selected_.isEmpty()) return;
        if (favorites_.contains(selected_))
            favorites_.remove(selected_);
        else
            favorites_.insert(selected_);
        QSettings().setValue("favorites", QStringList(favorites_.values()));
        rebuildLibrary();
        selectGame(selected_);
    });
    dl->addWidget(favorite_);
    auto* folder = action(t("Abrir pasta", "Open folder"));
    connect(folder, &QPushButton::clicked, this, [this] {
        if (games_.contains(selected_))
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(qs(games_[selected_].executable)).absolutePath()));
    });
    dl->addWidget(folder);
    dl->addStretch();
    dl->addWidget(label(t("Steam e Epic são iniciados pelo launcher da loja.",
                          "Steam and Epic games open through their store launcher."),
                        11, "#857C94"));
    columns->addWidget(details, 2);
    l->addLayout(columns, 1);
    return w;
}
QWidget* MainWindow::profilesPage() {
    auto* w = new QWidget;
    auto* l = column(w, 0);
    auto* top = new QHBoxLayout;
    profileGame_ = new QComboBox;
    profileGame_->setMinimumWidth(250);
    top->addWidget(profileGame_, 1);
    auto* save = action(t("Salvar perfil", "Save profile"), true);
    save->setObjectName("saveProfile");
    connect(save, &QPushButton::clicked, this, &MainWindow::saveProfile);
    top->addWidget(save);
    l->addLayout(top);
    auto* info = panel("Hero");
    auto* il = column(info, 18);
    il->addWidget(label(t("PERFIS POR JOGO", "PER-GAME PROFILES"), 11, "#FF94AF", true));
    il->addWidget(label(t("Organize o mapeamento de cada sessão.", "Organize your mapping for every session."), 23,
                        "#FFF0F5", true));
    il->addWidget(
        label(t("Os perfis ficam salvos no seu PC. Com o controle virtual ligado (Ajustes), o perfil do jogo em foco "
                "é aplicado automaticamente.",
                "Profiles are stored on your PC. With the virtual controller on (Settings), the profile of the game in "
                "focus is applied automatically."),
              12, "#CBB7C9"));
    l->addWidget(info);
    mapping_ = new QTableWidget(0, 2);
    mapping_->setObjectName("mappingTable");
    mapping_->setHorizontalHeaderLabels({t("BOTÃO DE ORIGEM", "SOURCE BUTTON"), t("DESTINO SALVO", "SAVED TARGET")});
    mapping_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    mapping_->verticalHeader()->hide();
    mapping_->setMinimumHeight(340);
    mapping_->setAlternatingRowColors(true);
    mapping_->setSelectionMode(QAbstractItemView::NoSelection);
    l->addWidget(mapping_, 1);
    auto* bottom = new QHBoxLayout;
    auto* reset = action(t("Restaurar padrão", "Reset defaults"));
    connect(reset, &QPushButton::clicked, this, [this] {
        if (profile_.game.empty()) return;
        for (int i = 0; i < mapping_->rowCount(); ++i) {
            auto* c = qobject_cast<QComboBox*>(mapping_->cellWidget(i, 1));
            if (c) c->setCurrentIndex(std::min(i, c->count() - 1));
        }
        dirty_ = true;
        profileStatus_->setText(t("Alterações não salvas", "Unsaved changes"));
    });
    bottom->addWidget(reset);
    auto* imp = action(t("Importar JSON", "Import JSON"));
    auto* exp = action(t("Exportar JSON", "Export JSON"));
    connect(imp, &QPushButton::clicked, this, &MainWindow::importProfile);
    connect(exp, &QPushButton::clicked, this, &MainWindow::exportProfile);
    bottom->addWidget(imp);
    bottom->addWidget(exp);
    bottom->addStretch();
    profileStatus_ = label("", 11, "#B5A2BA");
    bottom->addWidget(profileStatus_);
    l->addLayout(bottom);
    connect(profileGame_, qOverload<int>(&QComboBox::activated), this, [this] {
        if (!leaveProfile()) return;
        loadProfile();
    });
    return w;
}
QWidget* MainWindow::controllersPage() {
    auto* w = new QWidget;
    auto* l = column(w, 0);
    auto* top = new QHBoxLayout;
    device_ = new QComboBox;
    device_->setMinimumWidth(220);
    top->addWidget(device_, 1);
    model_ = new QComboBox;
    model_->setObjectName("controllerModel");
    model_->addItems({t("Detectar modelo automaticamente", "Detect model automatically"), "PS3 · DualShock 3",
                      "PS4 · DualShock 4", "PS5 · DualSense", "Xbox One", "Xbox Series X|S"});
    model_->setCurrentIndex(std::clamp(QSettings().value("controllerModel", 0).toInt(), 0, 5));
    top->addWidget(model_, 1);
    l->addLayout(top);
    auto* row = new QHBoxLayout;
    auto* stage = panel();
    auto* sl = column(stage);
    deviceInfo_ = label("", 13, "#B8D9C7", true);
    sl->addWidget(deviceInfo_);
    deviceArt_ = new ControllerArt;
    deviceArt_->setMinimumHeight(360);
    sl->addWidget(deviceArt_, 1);
    sl->addWidget(label(t("Foto real do controle com a entrada ao vivo • passe o mouse sobre um botão para ver o nome",
                          "Real photo of the controller with live input • hover a button to see its name"),
                        10, "#92869C"));
    row->addWidget(stage, 3);
    auto* live = panel();
    live->setMaximumWidth(360);
    auto* ll = column(live);
    ll->addWidget(label("INPUT LAB", 12, "#FF8AA7", true));
    inputInfo_ = label("", 11, "#B5A6BD");
    ll->addWidget(inputInfo_);
    ll->addWidget(label(t("GATILHOS", "TRIGGERS"), 10, "#92859E", true));
    lt_ = new QProgressBar;
    rt_ = new QProgressBar;
    lt_->setFormat("LT  %p%");
    rt_->setFormat("RT  %p%");
    ll->addWidget(lt_);
    ll->addWidget(rt_);
    auto* sticks = new QHBoxLayout;
    left_ = new StickScope;
    right_ = new StickScope;
    sticks->addWidget(left_);
    sticks->addWidget(right_);
    ll->addLayout(sticks);
    auto* captions = new QHBoxLayout;
    captions->addWidget(label("L / X · Y", 10, "#A49BAE"));
    captions->addWidget(label("R / X · Y", 10, "#A49BAE"));
    ll->addLayout(captions);
    auto* buttons = new QGridLayout;
    const QStringList names = {"A  ✕", "B  ○", "X  □",   "Y  △",   "LB  L1", "RB  R1", "↑",         "↓",
                               "←",    "→",    "LS  L3", "RS  R3", "Start",  "Back",   "Guide  PS", "Touch"};
    for (int i = 0; i < names.size(); ++i) {
        auto* b = label(names[i], 11, "#A79BAD", true);
        b->setAlignment(Qt::AlignCenter);
        b->setMinimumHeight(30);
        buttons->addWidget(b, i / 4, i % 4);
        buttonLeds_.push_back(b);
    }
    ll->addLayout(buttons);
    ll->addStretch();
    row->addWidget(live, 2);
    l->addLayout(row, 1);
    auto* extras = panel();
    auto* el = new QHBoxLayout(extras);
    el->setContentsMargins(20, 16, 20, 16);
    auto* dz = new QVBoxLayout;
    dz->addWidget(label(t("Zona morta da visualização", "Visualization deadzone"), 11, "#C6B6CE"));
    deadzone_ = new QSlider(Qt::Horizontal);
    deadzone_->setRange(0, 40);
    deadzone_->setValue(QSettings().value("monitorDeadzone", 10).toInt());
    connect(deadzone_, &QSlider::valueChanged, this, [this](int v) { QSettings().setValue("monitorDeadzone", v); });
    dz->addWidget(deadzone_);
    el->addLayout(dz, 1);
    auto* vibration = new QVBoxLayout;
    vibration->addWidget(label(t("Intensidade do teste de vibração", "Vibration test strength"), 11, "#C6B6CE"));
    rumble_ = new QSlider(Qt::Horizontal);
    rumble_->setRange(0, 100);
    rumble_->setValue(35);
    vibration->addWidget(rumble_);
    el->addLayout(vibration, 1);
    auto* test = action(t("Testar vibração", "Test vibration"));
    connect(test, &QPushButton::clicked, this, [this] {
        int i = device_->currentIndex();
        if (i < 0 || i >= int(pads_.size())) {
            notify(t("Conecte um controle para testar a vibração.", "Connect a controller to test vibration."));
            return;
        }
        const std::wstring id = pads_[i].id;
        if (!rumble_pad(id, rumble_->value())) {
            notify(pads_[i].bluetooth
                       ? t("Vibração por Bluetooth ainda não é suportada neste controle. Use o cabo USB.",
                           "Bluetooth vibration is not supported for this controller yet. Use USB.")
                       : t("Vibração indisponível neste controle.", "Vibration unavailable on this controller."));
            return;
        }
        QTimer::singleShot(650, this, [id] { rumble_pad(id, 0); });
    });
    el->addWidget(test);
    l->addWidget(extras);
    connect(model_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int n) {
        QSettings().setValue("controllerModel", n);
        const int art = selectedModel() ? selectedModel() : 5;
        deviceArt_->setModel(art);
        homeArt_->setModel(art);
    });
    connect(device_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { pollInput(); });
    return w;
}
QWidget* MainWindow::settingsPage() {
    auto* w = new QWidget;
    auto* l = column(w, 0);
    QSettings s;
    auto* behavior = panel();
    auto* bl = column(behavior);
    bl->addWidget(label(t("SESSÃO & WINDOWS", "SESSION & WINDOWS"), 12, "#F58CA8", true));
    auto check = [&](QVBoxLayout* layout, const QString& title, const char* key, bool value) {
        auto* c = new QCheckBox(title);
        c->setChecked(s.value(key, value).toBool());
        connect(c, &QCheckBox::toggled, this, [key](bool v) { QSettings().setValue(key, v); });
        layout->addWidget(c);
        return c;
    };
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    auto* startup = new QCheckBox(t("Iniciar com o Windows em segundo plano", "Start in background with Windows"));
    startup->setChecked(run.contains("Redretro"));
    connect(startup, &QCheckBox::toggled, this, &MainWindow::setStartup);
    bl->addWidget(startup);
    check(bl, t("Fechar a janela mantém o Redretro na bandeja", "Closing the window keeps Redretro in the tray"),
          "closeToTray", true);
    check(bl, t("Minimizar ao iniciar um jogo", "Minimize when launching a game"), "minimizeOnLaunch", false);
    check(bl, t("Animações de transição", "Page transition animations"), "animations", true);
    l->addWidget(behavior);
    auto* popup = panel();
    auto* pl = column(popup);
    pl->addWidget(label(t("POPUP NO JOGO", "IN-GAME POPUP"), 12, "#F58CA8", true));
    check(pl, t("Mostrar uma vez ao reconhecer um jogo", "Show once when a game is recognized"), "popupEnabled", true);
    pl->addWidget(label(t("Janela ou tela cheia sem bordas. Tela cheia exclusiva pode ocultar o popup.",
                          "Windowed or borderless fullscreen. Exclusive fullscreen may hide the popup."),
                        11, "#A798B2"));
    auto* options = new QHBoxLayout;
    auto* corner = new QComboBox;
    corner->addItems({t("Superior direito", "Top right"), t("Inferior direito", "Bottom right"),
                      t("Superior esquerdo", "Top left"), t("Inferior esquerdo", "Bottom left")});
    corner->setCurrentIndex(s.value("popupCorner", 0).toInt());
    connect(corner, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [](int n) { QSettings().setValue("popupCorner", n); });
    options->addWidget(corner, 1);
    auto* duration = new QSpinBox;
    duration->setRange(2, 10);
    duration->setValue(s.value("popupSeconds", 4).toInt());
    duration->setSuffix(" s");
    connect(duration, qOverload<int>(&QSpinBox::valueChanged), this,
            [](int n) { QSettings().setValue("popupSeconds", n); });
    options->addWidget(duration);
    auto* preview = action(t("Mostrar prévia", "Show preview"), true);
    preview->setObjectName("previewPopup");
    connect(preview, &QPushButton::clicked, this, &MainWindow::previewToast);
    options->addWidget(preview);
    pl->addLayout(options);
    l->addWidget(popup);

    // Virtual gamepad: install the Redretro driver and feed it from the physical controller.
    auto* virt = panel();
    auto* vl = column(virt);
    vl->addWidget(label(t("CONTROLE VIRTUAL", "VIRTUAL CONTROLLER"), 12, "#F58CA8", true));
    vl->addWidget(label(t("O driver do Redretro cria um controle próprio no Windows. O perfil do jogo em foco é "
                          "aplicado nele, sem XInput nem programas de terceiros.",
                          "The Redretro driver adds its own controller to Windows. The profile of the game in focus "
                          "is applied to it, with no XInput or third-party tools."),
                        11, "#A798B2"));
    driverStatus_ = label("", 12, "#E8DDEA", true);
    vl->addWidget(driverStatus_);
    virtualPad_ = new QCheckBox(t("Ativar controle virtual", "Enable virtual controller"));
    virtualPad_->setChecked(s.value("virtualPad", false).toBool());
    connect(virtualPad_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("virtualPad", on);
        setVirtualPad(on);
    });
    vl->addWidget(virtualPad_);
    auto* driverButtons = new QHBoxLayout;
    driverInstall_ = action(t("Instalar driver", "Install driver"), true);
    driverRemove_ = action(t("Remover driver", "Remove driver"));
    auto setup = [this](bool install) {
        setVirtualPad(false);
        if (!vpad::request_setup(install))
            notify(t("Instalação cancelada.", "Setup cancelled."));
        else
            notify(install ? t("Driver instalado. Se o Windows pedir, reinicie o PC.",
                               "Driver installed. Restart the PC if Windows asks for it.")
                           : t("Driver removido.", "Driver removed."));
        refreshDriver();
        if (virtualPad_->isChecked()) setVirtualPad(true);
    };
    connect(driverInstall_, &QPushButton::clicked, this, [setup] { setup(true); });
    connect(driverRemove_, &QPushButton::clicked, this, [setup] { setup(false); });
    driverButtons->addWidget(driverInstall_);
    driverButtons->addWidget(driverRemove_);
    driverButtons->addStretch();
    vl->addLayout(driverButtons);
    vl->addWidget(label(t("Build de teste: exige Secure Boot desligado e test signing ativo (o instalador liga o test "
                          "signing). Jogos com anti-cheat podem não abrir nesse modo. Para não ver o controle físico "
                          "e o virtual ao mesmo tempo, oculte o físico com o HidHide.",
                          "Test build: needs Secure Boot off and test signing on (the installer turns test signing "
                          "on). Games with anti-cheat may refuse to run in this mode. To keep games from seeing both "
                          "the physical and the virtual pad, hide the physical one with HidHide."),
                        11, "#857C94"));
    l->addWidget(virt);

    auto* about = panel();
    auto* al = column(about);
    al->addWidget(label("REDRETRO 26.12.0", 21, "#FFF1F6", true));
    al->addWidget(
        label(t("Criado por Wenderson Dias. Jogue do seu jeito.", "Created by Wenderson Dias. Play your way."), 13,
              "#BBADCA"));
    auto* links = new QHBoxLayout;
    auto* profiles = action(t("Abrir pasta de perfis", "Open profiles folder"));
    connect(profiles, &QPushButton::clicked, this,
            [] { QDesktopServices::openUrl(QUrl::fromLocalFile(qs(profile_directory()))); });
    links->addWidget(profiles);
    links->addStretch();
    al->addWidget(label(t("Fotos dos controles: Wikimedia Commons (Alphathon, DavidLoveXbox, Chris Woodrich, uKER), CC "
                          "BY-SA. Detalhes em CREDITS.md. Marcas pertencem aos donos.",
                          "Controller photos: Wikimedia Commons (Alphathon, DavidLoveXbox, Chris Woodrich, uKER), CC "
                          "BY-SA. See CREDITS.md. Marks belong to their owners."),
                        11, "#857C94"));
    al->addLayout(links);
    l->addWidget(about);
    l->addStretch();
    return w;
}
void MainWindow::navigate(int index) {
    if (pages_->currentIndex() == 2 && index != 2 && !leaveProfile()) {
        nav_[index]->setChecked(false);
        nav_[2]->setChecked(true);
        return;
    }
    const QStringList names = {t("Seu espaço de jogo", "Your gaming space"), t("Todos os seus jogos", "All your games"),
                               t("Um perfil para cada jogo", "A profile for every game"),
                               t("Conheça seu controle", "Meet your controller"), t("Do seu jeito", "Make it yours")};
    const QStringList hints = {
        t("Uma visão da sua próxima sessão.", "Your next session at a glance."),
        t("Steam, Epic Games e jogos adicionados por você.", "Steam, Epic Games and your own games."),
        t("Crie, organize e exporte seus mapeamentos.", "Create, organize and export your mappings."),
        t("Hardware real. Entradas em tempo real.", "Real hardware. Live input."),
        t("Inicialização, notificações e preferências.", "Startup, notifications and preferences.")};
    pages_->setCurrentIndex(index);
    for (int i = 0; i < nav_.size(); ++i) nav_[i]->setChecked(i == index);
    pageTitle_->setText(names[index]);
    pageHint_->setText(hints[index]);
    if (QSettings().value("animations", true).toBool()) {
        auto* effect = new QGraphicsOpacityEffect(pages_->currentWidget());
        pages_->currentWidget()->setGraphicsEffect(effect);
        auto* a = new QPropertyAnimation(effect, "opacity", effect);
        a->setDuration(180);
        a->setStartValue(.3);
        a->setEndValue(1);
        a->start(QAbstractAnimation::DeleteWhenStopped);
    }
}
void MainWindow::notify(const QString& message) {
    notice_->setText(message);
    noticeTimer_.start(6000);
}
void MainWindow::scanGames() {
    if (scan_.isRunning()) return;
    scanButton_->setEnabled(false);
    scanButton_->setText(t("Busca em andamento…", "Scanning…"));
    scan_.setFuture(QtConcurrent::run(installed_games));
}
void MainWindow::rebuildLibrary() {
    QSignalBlocker block(library_);
    QSignalBlocker profiles(profileGame_);
    QString pk = profileGame_->currentData().toString();
    library_->clear();
    recent_->clear();
    profileGame_->clear();
    auto keys = games_.keys();
    std::sort(keys.begin(), keys.end(), [this](auto a, auto b) {
        if (favorites_.contains(a) != favorites_.contains(b)) return favorites_.contains(a);
        return qs(games_[a].name).localeAwareCompare(qs(games_[b].name)) < 0;
    });
    for (const auto& key : keys) {
        const auto& g = games_[key];
        QString name = qs(g.name);
        profileGame_->addItem(name, key);
        bool match = name.contains(search_->text(), Qt::CaseInsensitive);
        int filter = storeFilter_->currentIndex();
        if (filter == 1) match &= g.source == L"Steam";
        if (filter == 2) match &= g.source == L"Epic";
        if (filter == 3) match &= g.source == L"Manual";
        if (filter == 4) match &= favorites_.contains(key);
        if (match) {
            auto* item =
                new QListWidgetItem((favorites_.contains(key) ? "★  " : "") + name + "\n" + qs(g.source).toUpper());
            item->setData(Qt::UserRole, key);
            item->setToolTip(qs(g.executable));
            library_->addItem(item);
            if (key == selected_) library_->setCurrentItem(item);
        }
        if (recent_->count() < 4) {
            auto* item = new QListWidgetItem(name + "   /   " + qs(g.source));
            item->setData(Qt::UserRole, key);
            recent_->addItem(item);
        }
    }
    if (library_->count() == 0) {
        auto* empty = new QListWidgetItem(t("Nenhum jogo nesta seleção.\nAtualize as lojas ou adicione um executável.",
                                            "No games in this selection.\nRefresh stores or add an executable."));
        empty->setFlags(Qt::NoItemFlags);
        library_->addItem(empty);
    }
    gameCount_->setText(QString::number(games_.size()));
    int pi = profileGame_->findData(pk);
    profileGame_->setCurrentIndex(pi >= 0 ? pi : 0);
    if (selected_.isEmpty() && !keys.empty())
        selectGame(keys.front());
    else if (!games_.contains(selected_)) {
        selected_.clear();
        launch_->setEnabled(false);
    }
    if (!dirty_) loadProfile();
}
void MainWindow::selectGame(const QString& key) {
    if (!games_.contains(key)) return;
    selected_ = key;
    const auto& g = games_[key];
    selectedTitle_->setText(qs(g.name));
    selectedInfo_->setText(qs(g.source) + "\n\n" + QDir::toNativeSeparators(qs(g.executable)));
    launch_->setEnabled(true);
    favorite_->setText(favorites_.contains(key) ? t("★  Favoritado", "★  Favorited")
                                                : t("☆  Favoritar", "☆  Favorite"));
}
void MainWindow::addGame() {
    auto path =
        QFileDialog::getOpenFileName(this, t("Adicionar executável", "Add executable"), {}, "Windows games (*.exe)");
    if (path.isEmpty()) return;
    QFileInfo f(path);
    QString k = keyFor(path);
    games_.insert(k, {0, f.completeBaseName().toStdWString(), path.toStdWString()});
    QSettings s;
    auto paths = s.value("manualGames").toStringList();
    if (!paths.contains(path, Qt::CaseInsensitive)) paths << path;
    s.setValue("manualGames", paths);
    selected_ = k;
    rebuildLibrary();
    selectGame(k);
}
void MainWindow::launchGame() {
    if (!games_.contains(selected_)) return;
    const auto g = games_[selected_];
    bool ok = false;
    if (!g.launchUri.empty())
        ok = QDesktopServices::openUrl(QUrl(qs(g.launchUri)));
    else
        ok = QProcess::startDetached(qs(g.executable), {}, QFileInfo(qs(g.executable)).absolutePath());
    notify(ok ? t("Inicialização solicitada.", "Launch requested.")
              : t("Não foi possível iniciar o jogo. Verifique a instalação.",
                  "Could not launch the game. Check its installation."));
    if (ok && QSettings().value("minimizeOnLaunch", false).toBool()) showMinimized();
}
void MainWindow::loadProfile() {
    auto key = profileGame_->currentData().toString();
    if (!games_.contains(key)) {
        mapping_->setRowCount(0);
        return;
    }
    profile_ = load_profile(games_[key].name);
    loadingProfile_ = true;
    mapping_->setRowCount(int(profile_.mappings.size()));
    const QStringList targets = {"A",    "B",  "X",  "Y",       "LB",        "RB",        "LT",         "RT",  "Start",
                                 "Back", "LS", "RS", "DPad Up", "DPad Down", "DPad Left", "DPad Right", "None"};
    for (int i = 0; i < mapping_->rowCount(); ++i) {
        auto* item = new QTableWidgetItem(qs(profile_.mappings[i].source));
        item->setFlags(Qt::ItemIsEnabled);
        mapping_->setItem(i, 0, item);
        auto* c = new QComboBox;
        c->addItems(targets);
        QString saved = qs(profile_.mappings[i].target);
        if (c->findText(saved) < 0) c->addItem(saved);
        c->setCurrentText(saved);
        mapping_->setCellWidget(i, 1, c);
        mapping_->setRowHeight(i, 52);
        connect(c, &QComboBox::currentTextChanged, this, [this](const QString&) {
            if (!loadingProfile_) {
                dirty_ = true;
                profileStatus_->setText(t("Alterações não salvas", "Unsaved changes"));
            }
        });
    }
    loadingProfile_ = false;
    dirty_ = false;
    profileStatus_->setText(t("Perfil local carregado", "Local profile loaded"));
}
void MainWindow::saveProfile() {
    if (profile_.game.empty()) return;
    for (int i = 0; i < mapping_->rowCount(); ++i)
        profile_.mappings[i].target =
            qobject_cast<QComboBox*>(mapping_->cellWidget(i, 1))->currentText().toStdWString();
    if (save_profile(profile_)) {
        dirty_ = false;
        profileStatus_->setText(t("Salvo no computador", "Saved on this computer"));
        notify(t("Perfil salvo.", "Profile saved."));
        applySessionMapping(); // takes effect at once if this game is the one being played
    } else
        notify(t("Falha ao salvar perfil.", "Failed to save profile."));
}
bool MainWindow::leaveProfile() {
    if (!dirty_) return true;
    auto result =
        QMessageBox::question(this, "Redretro", t("Salvar as alterações do perfil?", "Save profile changes?"),
                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (result == QMessageBox::Cancel) return false;
    if (result == QMessageBox::Save) {
        saveProfile();
        return !dirty_;
    }
    dirty_ = false;
    return true;
}
void MainWindow::exportProfile() {
    if (profile_.game.empty()) return;
    auto path = QFileDialog::getSaveFileName(this, t("Exportar perfil", "Export profile"), qs(profile_.game) + ".json",
                                             "JSON (*.json)");
    if (path.isEmpty()) return;
    QJsonArray rows;
    for (int i = 0; i < mapping_->rowCount(); ++i)
        rows.append(QJsonObject{{"source", mapping_->item(i, 0)->text()},
                                {"target", qobject_cast<QComboBox*>(mapping_->cellWidget(i, 1))->currentText()}});
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) &&
        f.write(QJsonDocument(QJsonObject{{"game", qs(profile_.game)}, {"mappings", rows}}).toJson()) >= 0 &&
        f.commit())
        notify(t("Perfil exportado.", "Profile exported."));
    else
        notify(t("Falha na exportação.", "Export failed."));
}
void MainWindow::importProfile() {
    if (profile_.game.empty()) return;
    auto path = QFileDialog::getOpenFileName(this, t("Importar perfil", "Import profile"), {}, "JSON (*.json)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    auto doc = QJsonDocument::fromJson(f.readAll());
    auto rows = doc.object().value("mappings").toArray();
    if (rows.isEmpty() || rows.size() > 64) {
        notify(t("Arquivo de perfil inválido.", "Invalid profile file."));
        return;
    }
    for (const auto& v : rows) {
        auto obj = v.toObject();
        for (int i = 0; i < mapping_->rowCount(); ++i)
            if (mapping_->item(i, 0)->text() == obj["source"].toString()) {
                auto* c = qobject_cast<QComboBox*>(mapping_->cellWidget(i, 1));
                if (c->findText(obj["target"].toString()) >= 0) c->setCurrentText(obj["target"].toString());
            }
    }
    notify(t("Perfil importado. Salve para manter as alterações.", "Profile imported. Save to keep changes."));
}
int MainWindow::selectedModel() const {
    if (model_ && model_->currentIndex() > 0) return model_->currentIndex();
    int i = device_ ? device_->currentIndex() : -1;
    return i >= 0 && i < int(pads_.size()) ? pads_[i].model : 0;
}
QString MainWindow::modelName() const {
    static const QStringList names = {"XInput / Xbox-compatible", "PS3 · DualShock 3", "PS4 · DualShock 4",
                                      "PS5 · DualSense",          "Xbox One",          "Xbox Series X|S"};
    return names[std::clamp(selectedModel(), 0, 5)];
}
void MainWindow::refreshDevices() {
    auto next = controllers();
    QString old = device_->currentData().toString();
    QSignalBlocker b(device_);
    device_->clear();
    pads_ = next;
    for (const auto& p : pads_) device_->addItem(qs(p.name), qs(p.id));
    int idx = device_->findData(old);
    device_->setCurrentIndex(idx < 0 ? 0 : idx);
    deviceCount_->setText(QString::number(pads_.size()));
    if (pads_.empty()) device_->addItem(t("Nenhum controle conectado", "No controller connected"));
    homeDevice_->setText(pads_.empty() ? t("Conecte um controle", "Connect a controller") : modelName());
    const int art = selectedModel() ? selectedModel() : 5;
    deviceArt_->setModel(art);
    homeArt_->setModel(art);
    // The virtual pad follows the controller picked on the Controllers page.
    feeder_.setSource(pads_.empty() ? std::wstring() : device_->currentData().toString().toStdWString());
    pollInput();
}
void MainWindow::pollInput() {
    const int i = device_->currentIndex();
    const bool known = i >= 0 && i < int(pads_.size());
    PadInfo pad;
    bool live = known && read_pad(pads_[i].id, pad);
    lt_->setValue(pad.leftTrigger * 100 / 255);
    rt_->setValue(pad.rightTrigger * 100 / 255);
    left_->x = pad.lx / 32768.f;
    left_->y = pad.ly / 32768.f;
    right_->x = pad.rx / 32768.f;
    right_->y = pad.ry / 32768.f;
    left_->dead = right_->dead = deadzone_->value();
    left_->update();
    right_->update();
    ControllerState s;
    s.buttons = pad.buttons;
    s.lt = pad.leftTrigger / 255.f;
    s.rt = pad.rightTrigger / 255.f;
    s.lx = pad.lx / 32768.f;
    s.ly = pad.ly / 32768.f;
    s.rx = pad.rx / 32768.f;
    s.ry = pad.ry / 32768.f;
    deviceArt_->setState(s, live);
    homeArt_->setState(s, live);
    const unsigned bits[] = {PadBit::A,     PadBit::B,    PadBit::X,     PadBit::Y,       PadBit::LB, PadBit::RB,
                             PadBit::Up,    PadBit::Down, PadBit::Left,  PadBit::Right,   PadBit::LS, PadBit::RS,
                             PadBit::Start, PadBit::Back, PadBit::Guide, PadBit::Touchpad};
    // Restyling labels is costly: only touch the ones whose state changed.
    for (int n = 0; n < buttonLeds_.size(); ++n) {
        const bool on = pad.buttons & bits[n];
        if (buttonLeds_[n]->property("on").isValid() && buttonLeds_[n]->property("on").toBool() == on) continue;
        buttonLeds_[n]->setProperty("on", on);
        buttonLeds_[n]->setStyleSheet(on ? "background:#E9365A;color:white;border-radius:6px;font-weight:700;"
                                         : "background:#282432;color:#9D8FA9;border-radius:6px;");
    }
    const QString battery =
        known && pads_[i].batteryPercent >= 0 ? QString("  ·  🔋 %1%").arg(pads_[i].batteryPercent) : QString();
    const QString source =
        known && pads_[i].playstation ? (pads_[i].bluetooth ? "HID Bluetooth" : "HID USB") : "XInput";
    inputInfo_->setText(
        live    ? source + t(" • ao vivo", " • live") + battery
        : known ? t("Aguardando dados do controle… pressione um botão.", "Waiting for controller data… press a button.")
                : t("Sem entradas disponíveis", "No input available"));
    deviceInfo_->setText(pads_.empty() ? t("Nenhum dispositivo conectado", "No device connected")
                         : live        ? t("● Conectado  /  ", "● Connected  /  ") + modelName()
                                       : t("◌ Detectado  /  ", "◌ Detected  /  ") + modelName());
}
void MainWindow::refreshForeground() {
    auto fg = foreground_game();
    QString match;
    if (fg) {
        const QString path = keyFor(qs(fg->executable));
        if (games_.contains(path))
            match = path;
        else
            for (auto it = games_.cbegin(); it != games_.cend(); ++it)
                if (!it->installDirectory.empty() && path.startsWith(keyFor(qs(it->installDirectory)) + "/")) {
                    match = it.key();
                    break;
                }
    }
    if (sessionKey_ != match) {
        sessionKey_ = match;
        applySessionMapping();
    }
    session_->setText(match.isEmpty() ? t("Nenhum jogo", "No game") : qs(games_[match].name));
    if (fg && !match.isEmpty() && !notified_.contains(fg->pid) && QSettings().value("popupEnabled", true).toBool()) {
        notified_.insert(fg->pid);
        POINT p{};
        RECT rect{};
        GetWindowRect(GetForegroundWindow(), &rect);
        p.x = (rect.left + rect.right) / 2;
        p.y = (rect.top + rect.bottom) / 2;
        QScreen* screen = QGuiApplication::primaryScreen();
        auto monitor = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info))
            for (auto* s : QGuiApplication::screens())
                if (s->name() == QString::fromWCharArray(info.szDevice)) screen = s;
        showGameToast(qs(games_[match].name), screen);
    }
}
void MainWindow::refreshDriver() {
    const auto st = vpad::driver_status();
    QString text;
    if (feeder_.running())
        text = t("● Controle virtual ativo", "● Virtual controller running");
    else if (st.installed)
        text = t("● Driver instalado e pronto", "● Driver installed and ready");
    else if (!QFileInfo::exists(qs(vpad::package_directory()) + "/RedretroVhid.inf"))
        text = t("○ Pacote do driver não encontrado ao lado do Redretro.exe",
                 "○ Driver package not found next to Redretro.exe");
    else
        text = st.testSigning ? t("○ Driver não instalado", "○ Driver not installed")
                              : t("○ Driver não instalado  ·  test signing desligado",
                                  "○ Driver not installed  ·  test signing off");
    driverStatus_->setText(text);
    driverRemove_->setEnabled(st.installed);
}
void MainWindow::setVirtualPad(bool on) {
    if (!on) {
        feeder_.stop();
    } else if (!feeder_.running()) {
        applySessionMapping();
        if (!feeder_.start())
            notify(vpad::driver_status().installed ? t("Não foi possível abrir o controle virtual (erro %1).",
                                                       "Could not open the virtual controller (error %1).")
                                                         .arg(feeder_.lastError())
                                                   : t("Instale o driver para usar o controle virtual.",
                                                       "Install the driver to use the virtual controller."));
    }
    refreshDriver();
}
void MainWindow::applySessionMapping() {
    // Outside a known game the virtual pad mirrors the physical one button for button.
    if (sessionKey_.isEmpty() || !games_.contains(sessionKey_))
        feeder_.setMapping(vpad::identity_mapping());
    else
        feeder_.setMapping(vpad::mapping_from_profile(load_profile(games_[sessionKey_].name)));
}
void MainWindow::showGameToast(const QString& title, QScreen* screen) {
    QSettings s;
    popup_->showToast("REDRETRO  •  " + title,
                      pads_.empty() ? t("Nenhum controle conectado", "No controller connected") : modelName(), screen,
                      s.value("popupSeconds", 4).toInt() * 1000, s.value("popupCorner", 0).toInt());
}
void MainWindow::previewToast() {
    showGameToast(t("Prévia de notificação", "Notification preview"), screen());
}
void MainWindow::setStartup(bool on) {
    QSettings run("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run", QSettings::NativeFormat);
    if (on)
        run.setValue("Redretro",
                     "\"" + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + "\" --background");
    else
        run.remove("Redretro");
    run.sync();
    notify(run.status() == QSettings::NoError
               ? t("Preferência de inicialização salva.", "Startup preference saved.")
               : t("Falha ao salvar inicialização.", "Failed to save startup preference."));
}
void MainWindow::showFromTray() {
    showNormal();
    raise();
    activateWindow();
    SetForegroundWindow(reinterpret_cast<HWND>(winId()));
}
void MainWindow::openGameEditor() {
    refreshForeground();
    if (!sessionKey_.isEmpty() && leaveProfile()) {
        selectGame(sessionKey_);
        profileGame_->setCurrentIndex(profileGame_->findData(sessionKey_));
        loadProfile();
    }
    showFromTray();
    navigate(2);
}
void MainWindow::closeEvent(QCloseEvent* e) {
    if (!leaveProfile()) {
        e->ignore();
        return;
    }
    if (!quitting_ && QSettings().value("closeToTray", true).toBool() && tray_->isVisible()) {
        hide();
        e->ignore();
        return;
    }
    e->accept();
    qApp->quit();
}
