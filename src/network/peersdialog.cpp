#include "peersdialog.h"
#include <QAbstractSocket>
#include <QByteArray>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QPushButton>
#include <QSet>
#include <QTimer>
#include <QUdpSocket>
#include <QUuid>
#include <QVBoxLayout>

namespace {
constexpr quint16 Port=45453;
constexpr int PacketCap=128;
constexpr int LimitPeers=24;
constexpr int LimitInterfaces=4;
constexpr int ListenSeconds=60;
constexpr int SearchMs=3200;
const auto WireTag=QStringLiteral("expense-pair/1");

// Сообщение поиска: тип и случайный код запроса. Записи расходов в него не входят.
struct Packet { QString action, nonce; };
bool isNonce(const QString &nonce) {
    return nonce.size()==36
           && QUuid(nonce).toString(QUuid::WithoutBraces)==nonce
           && !QUuid(nonce).isNull();
}
QByteArray encode(const Packet &p) {
    return QJsonDocument(QJsonObject{{QStringLiteral("app"),WireTag},
        {QStringLiteral("type"),p.action},{QStringLiteral("nonce"),p.nonce}}).toJson(QJsonDocument::Compact);
}
// Принимает только сообщения этого протокола с известным типом и корректным идентификатором поиска.
bool decode(const QByteArray &v, Packet &p) {
    if(v.isEmpty()||v.size()>PacketCap)return false;
    QJsonParseError err{};
    const auto doc=QJsonDocument::fromJson(v,&err);
    if(err.error!=QJsonParseError::NoError||!doc.isObject())return false;
    const auto o=doc.object();
    const auto kind=o.value(QStringLiteral("type")).toString();
    const auto nonce=o.value(QStringLiteral("nonce")).toString();
    if(o.size()!=3||o.value(QStringLiteral("app")).toString()!=WireTag||
        (kind!=QStringLiteral("query")&&kind!=QStringLiteral("reply"))||!isNonce(nonce))return false;
    p={kind,nonce};
    return true;
}
bool privateIp(const QHostAddress &ip) {
    if(ip.protocol()!=QAbstractSocket::IPv4Protocol)return false;
    const quint32 n=ip.toIPv4Address();
    return (n & 0xFF000000U)==0x0A000000U ||
           (n & 0xFFF00000U)==0xAC100000U ||
           (n & 0xFFFF0000U)==0xC0A80000U;
}
// Адреса и подсети доступных интерфейсов для локального поиска по IPv4.
struct LocalNetworks {
    QList<QPair<QHostAddress,int>> segments;
    QSet<QHostAddress> own;
    QSet<QHostAddress> broadcasts;
    // Устройство должно быть в одной из выбранных подсетей; собственный и широковещательный адреса не подходят.
    bool sameSubnet(const QHostAddress &ip)const{
        if(!privateIp(ip)||own.contains(ip)||broadcasts.contains(ip))return false;
        for(const auto &[address,prefix]:segments)
            if(ip.isInSubnet(address,prefix))return true;
        return false;
    }
};
// Берёт только активные частные IPv4-интерфейсы с доступным широковещательным адресом.
LocalNetworks readNetworks() {
    LocalNetworks result;
    for(const auto &iface:QNetworkInterface::allInterfaces()){
        const auto flags=iface.flags();
        if(!flags.testFlag(QNetworkInterface::IsUp)||!flags.testFlag(QNetworkInterface::IsRunning)||
            flags.testFlag(QNetworkInterface::IsLoopBack)||!flags.testFlag(QNetworkInterface::CanBroadcast))continue;
        for(const auto &e:iface.addressEntries()){
            if(!privateIp(e.ip())||!privateIp(e.broadcast())||e.prefixLength()<8||e.prefixLength()>30)continue;
            result.own.insert(e.ip());
            if(result.broadcasts.size()<LimitInterfaces) {
                result.broadcasts.insert(e.broadcast());
                result.segments.append({e.ip(),e.prefixLength()});
            }
        }
    }
    return result;
}

// Ищет другие экземпляры приложения в локальной сети, пока пользователь разрешает видимость.
class PeersDialog final : public QDialog {
public:
    explicit PeersDialog(QWidget *parent) : QDialog(parent) {
        setWindowTitle(tr("Поиск устройства в локальной сети"));resize(540,370);
        auto *root=new QVBoxLayout(this);
        auto *hint=new QLabel(tr("Откройте это окно на обоих устройствах в одной доверенной сети и "
            "включите видимость. Поиск показывает только локальный IPv4 второго устройства. "
            "Записи, суммы и идентификаторы расходов не передаются. Синхронизации нет."),this);
        hint->setWordWrap(true);
        hint->setTextFormat(Qt::PlainText);
        root->addWidget(hint);
        visible_=new QPushButton(tr("Включить видимость на 60 секунд"),this);
        search_=new QPushButton(tr("Однократный поиск"),this);search_->setEnabled(false);
        root->addWidget(visible_);root->addWidget(search_);
        list_=new QListWidget(this);root->addWidget(list_,1);
        status_=new QLabel(tr("Выключено. Приложение не использует сеть, пока вы не включите видимость."),this);
        status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);
        root->addWidget(status_);
        auto *close=new QDialogButtonBox(QDialogButtonBox::Close,this);root->addWidget(close);
        connect(close,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(visible_,&QPushButton::clicked,this,[this]{if(enabled_) stop();else start();});
        connect(search_,&QPushButton::clicked,this,[this]{search();});
        connect(&socket_,&QUdpSocket::readyRead,this,[this]{receive();});
        expiry_.setSingleShot(true);
        connect(&expiry_,&QTimer::timeout,this,[this]{stop();});
        queryExpiry_.setSingleShot(true);
        connect(&queryExpiry_,&QTimer::timeout,this,[this]{
            nonce_.clear();
            if(enabled_) {
                search_->setEnabled(true);
                status_->setText(list_->count()?tr("Найдено устройств: %1. Никакие расходы не передавались.").arg(list_->count())
                    :tr("Другие устройства не ответили. Проверьте видимость и локальный UDP-порт %1.").arg(Port));
            }
        });
    }
private:
    // Открывает UDP-порт на время видимости; сам поиск при этом ещё не запускается.
    void start() {
        networks_=readNetworks();
        if(networks_.broadcasts.isEmpty()){
            status_->setText(tr("Нет активного частного IPv4-интерфейса с широковещанием."));
            return;
        }
        // На одном компьютере предполагается одна установка. Если порт занят, привязка не удастся.
        if(!socket_.bind(QHostAddress::AnyIPv4,Port,QAbstractSocket::DontShareAddress)){
            status_->setText(tr("Не удалось открыть UDP %1: %2").arg(Port).arg(socket_.errorString()));
            return;
        }
        enabled_=true;visible_->setText(tr("Отключить видимость"));search_->setEnabled(true);
        status_->setText(tr("Видимость активна 60 секунд. Поиск запускается отдельно."));
        clock_.start();received_.clear();list_->clear();limited_.clear();replyWindow_.invalidate();
        expiry_.start(ListenSeconds*1000);
    }
    // Закрывает порт и отменяет поиск, чтобы поздний ответ не обновил закрытую сессию.
    void stop() {
        enabled_=false;expiry_.stop();queryExpiry_.stop();nonce_.clear();socket_.close();
        visible_->setText(tr("Включить видимость на 60 секунд"));search_->setEnabled(false);
        status_->setText(tr("Выключено. UDP-порт закрыт."));
    }
    // Новый код связывает ответы с конкретным поиском, а таймер ограничивает время ожидания.
    void search() {
        if(!enabled_||queryExpiry_.isActive())return;
        nonce_=QUuid::createUuid().toString(QUuid::WithoutBraces);
        received_.clear();list_->clear();search_->setEnabled(false);
        const auto bytes=encode({QStringLiteral("query"),nonce_});
        int written=0;
        for(const auto &address:networks_.broadcasts)
            if(socket_.writeDatagram(bytes,address,Port)==bytes.size())++written;
        if(!written){
            nonce_.clear();search_->setEnabled(true);
            status_->setText(tr("Не удалось отправить объявление: %1").arg(socket_.errorString()));return;
        }
        status_->setText(tr("Ждём ответ до %1 секунд. Передан только случайный код этого поиска.").arg(SearchMs/1000+1));
        queryExpiry_.start(SearchMs);
    }
    // Читает очередь порциями. Ответы прошлых поисков и повторные адреса не попадают в список.
    void receive() {
        int burst=24;
        while(enabled_&&socket_.hasPendingDatagrams()&&burst-->0){
            const auto num=socket_.pendingDatagramSize();
            const auto d=socket_.receiveDatagram(PacketCap);
            Packet packet;
            if(!d.isValid()||num<1||num>PacketCap||d.senderPort()!=Port||
                !networks_.sameSubnet(d.senderAddress())||!decode(d.data(),packet))continue;
            auto source=d.senderAddress();
            if(packet.action==QStringLiteral("reply")){
                if(nonce_.isEmpty()||nonce_!=packet.nonce||received_.contains(source)||received_.size()>=LimitPeers)continue;
                received_.insert(source);list_->addItem(source.toString());
            }else{
                const auto t=clock_.elapsed();
                if(!replyWindow_.isValid()||replyWindow_.elapsed()>=1000){replyWindow_.start();replies_=0;}
                if(replies_>=8 || (limited_.contains(source)&&t-limited_.value(source)<1000))continue;
                if(limited_.size()>=LimitPeers&&!limited_.contains(source))limited_.erase(limited_.begin());
                const auto bytes=encode({QStringLiteral("reply"),packet.nonce});
                if(bytes.size()<=d.data().size()) {
                    limited_.insert(source,t);++replies_;
                    socket_.writeDatagram(bytes,source,Port);
                }
            }
        }
        if(enabled_&&socket_.hasPendingDatagrams())
            QTimer::singleShot(0,this,[this]{receive();});
    }
    QUdpSocket socket_;
    QTimer expiry_,queryExpiry_;
    QElapsedTimer clock_,replyWindow_;
    LocalNetworks networks_;
    QHash<QHostAddress,qint64> limited_;
    QSet<QHostAddress> received_;
    QString nonce_;
    int replies_{};
    bool enabled_{};
    QPushButton *visible_,*search_;
    QListWidget *list_;
    QLabel *status_;
};
}

void showExpensePeers(QWidget *parent) {
    PeersDialog dialog(parent);
    dialog.exec();
}
