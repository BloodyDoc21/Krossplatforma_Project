#include "ratesdialog.h"
#include "expensetracker.h"
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QSaveFile>
#include <QTableWidget>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace {
constexpr int ResponseCap=128*1024;
constexpr int TimeoutMs=7000;
constexpr int Ttl=3600;
const QUrl Endpoint(QStringLiteral("https://open.er-api.com/v6/latest/USD"));
const QStringList Shown={QStringLiteral("USD"),QStringLiteral("EUR"),QStringLiteral("CNY"),
                         QStringLiteral("GBP"),QStringLiteral("KZT"),QStringLiteral("JPY")};
QElapsedTimer lastAttempt;

// Курсы в рублях за единицу валюты с отдельными датами публикации и загрузки.
struct Rates {
    QDateTime asOf,fetched;
    QMap<QString,double> rublePerUnit;
    bool usable() const { return asOf.isValid() && fetched.isValid() && !rublePerUnit.isEmpty(); }
    // Срок кэша отсчитывается от загрузки; дата публикации нужна для отдельного предупреждения.
    bool fresh(const QDateTime &now=QDateTime::currentDateTimeUtc()) const {
        return usable() && fetched<=now && fetched.secsTo(now)<Ttl;
    }
};

bool positive(const QJsonValue &v){
    return v.isDouble()&&std::isfinite(v.toDouble())&&v.toDouble()>0&&v.toDouble()<=1e9;
}
bool objectFrom(const QByteArray &v,QJsonObject &obj,QString &err){
    if(v.size()>ResponseCap){
        err=QObject::tr("Ответ слишком большой.");return false;
    }
    QJsonParseError p{};
    const auto json=QJsonDocument::fromJson(v,&p);
    if(p.error!=QJsonParseError::NoError||!json.isObject()){
        err=QObject::tr("Некорректный JSON.");return false;
    }
    obj=json.object();return true;
}
// API даёт курсы к доллару. Деление курса RUB на курс валюты даёт рубли за её единицу.
bool parseApi(const QByteArray &v,const QDateTime &now,Rates &rates,QString &error){
    QJsonObject o;
    if(!objectFrom(v,o,error))return false;
    if(o.value(QStringLiteral("result")).toString()!=QStringLiteral("success")||
        o.value(QStringLiteral("base_code")).toString()!=QStringLiteral("USD")){
        error=QObject::tr("Сервис не вернул курсы с базой USD.");return false;
    }
    const auto timestamp=o.value(QStringLiteral("time_last_update_unix"));
    const auto raw=o.value(QStringLiteral("rates")).toObject();
    const auto rub=raw.value(QStringLiteral("RUB")),usd=raw.value(QStringLiteral("USD"));
    const double t=timestamp.toDouble();
    if(!timestamp.isDouble()||t<1577836800.0||t>qreal(now.addSecs(3600).toSecsSinceEpoch())||
        std::floor(t)!=t||!positive(rub)||!positive(usd)||usd.toDouble()!=1.0){
        error=QObject::tr("В ответе нет допустимого курса RUB или даты публикации.");return false;
    }
    Rates x;
    x.asOf=QDateTime::fromSecsSinceEpoch(qint64(t),QTimeZone::utc());
    x.fetched=now.toUTC();
    for(const auto &code:Shown){
        const auto value=raw.value(code);
        if(positive(value)){
            const auto v2=rub.toDouble()/value.toDouble();
            if(std::isfinite(v2)&&v2>0&&v2<=1e9)x.rublePerUnit.insert(code,v2);
        }
    }
    if(!x.usable()||!x.rublePerUnit.contains(QStringLiteral("USD"))){
        error=QObject::tr("В ответе нет допустимых курсов.");return false;
    }
    rates=std::move(x);return true;
}

// Принимает только известную версию кэша с курсом USD и согласованными датами.
bool parseCache(const QByteArray &v,const QDateTime &now,Rates &rates,QString &err){
    QJsonObject o;
    if(!objectFrom(v,o,err))return false;
    Rates x;
    x.asOf=QDateTime::fromString(o.value(QStringLiteral("published")).toString(),Qt::ISODate);
    x.fetched=QDateTime::fromString(o.value(QStringLiteral("fetched")).toString(),Qt::ISODate);
    const auto entries=o.value(QStringLiteral("rubPerUnit")).toObject();
    for(const auto &code:Shown){
        const auto value=entries.value(code);
        if(positive(value))x.rublePerUnit.insert(code,value.toDouble());
    }
    if(o.value(QStringLiteral("version")).toInt(-1)!=1||!x.usable()||
       !x.rublePerUnit.contains(QStringLiteral("USD"))||x.fetched>now||
       x.asOf>x.fetched.addSecs(3600)){
        err=QObject::tr("Кэш повреждён или его дата недействительна.");return false;
    }
    rates=std::move(x);
    return true;
}
// Проверяет размер и полноту чтения до разбора: неполный файл не должен дать частичную таблицу.
bool loadCache(const QString &path,Rates &rates,QString &error){
    const QFileInfo target(path);
    if(target.isSymLink()||!target.isFile()){
        error=QObject::tr("Нет обычного файла кэша.");return false;
    }
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)){error=file.errorString();return false;}
    if(file.size()>ResponseCap){error=QObject::tr("Кэш слишком большой.");return false;}
    const auto bytes=file.read(ResponseCap+1);
    if(file.error()!=QFileDevice::NoError||bytes.size()>ResponseCap||!file.atEnd()){
        error=QObject::tr("Не удалось прочитать кэш целиком.");return false;
    }
    return parseCache(bytes,QDateTime::currentDateTimeUtc(),rates,error);
}
// Записывает кэш через временный файл, чтобы при сбое не затереть рабочие курсы.
bool saveCache(const QString &path,const Rates &rates,QString &error){
    const QFileInfo target(path);
    if(target.isSymLink()){
        error=QObject::tr("Файл кэша не должен быть ссылкой.");return false;
    }
    if(!QDir().mkpath(target.absolutePath())){
        error=QObject::tr("Не удалось создать каталог приложения.");return false;
    }
    QJsonObject set;
    for(auto i=rates.rublePerUnit.cbegin();i!=rates.rublePerUnit.cend();++i)set.insert(i.key(),i.value());
    const QJsonObject data={{QStringLiteral("version"),1},
        {QStringLiteral("published"),rates.asOf.toUTC().toString(Qt::ISODate)},
        {QStringLiteral("fetched"),rates.fetched.toUTC().toString(Qt::ISODate)},
        {QStringLiteral("rubPerUnit"),set}};
    const auto bytes=QJsonDocument(data).toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit()){
        error=file.errorString();return false;
    }
    return true;
}
QString defaultCachePath(){
    return QDir(expenseDataDirectory()).filePath(QStringLiteral("exchange-rates-v1.json"));
}
QString stamp(const QDateTime &t){return t.toLocalTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"));}
QString prettyAge(const QDateTime &t){
    const auto mins=qMax<qint64>(0,t.secsTo(QDateTime::currentDateTimeUtc())/60);
    return mins<60?QObject::tr("%1 мин").arg(mins):QObject::tr("%1 ч %2 мин").arg(mins/60).arg(mins%60);
}
bool quote(const Rates &rates,const QString &code,double rubles,double &value){
    const auto perUnit=rates.rublePerUnit.value(code);
    if(!std::isfinite(rubles)||rubles<0||perUnit<=0)return false;
    value=rubles/perUnit;
    return std::isfinite(value);
}

// Пересчитывает суммы локально по кэшу курсов; обращается к сервису по кнопке обновления.
class RatesDialog final : public QDialog {
public:
    explicit RatesDialog(QWidget *parent,QString path=defaultCachePath(),QUrl endpoint=Endpoint, int timeout=TimeoutMs)
        :QDialog(parent),path_(std::move(path)),url_(std::move(endpoint)),timeout_(timeout) {
        setWindowTitle(tr("Курсы валют к рублю"));resize(610,455);
        auto *root=new QVBoxLayout(this);
        auto *intro=new QLabel(tr("Справочный калькулятор. Сумма остаётся на устройстве: в сеть отправляется "
            "только запрос публичных курсов. Расходы не изменяются."),this);
        intro->setTextFormat(Qt::PlainText);intro->setWordWrap(true);root->addWidget(intro);
        amount_=new QDoubleSpinBox(this);amount_->setRange(0,1000000000);amount_->setDecimals(2);
        amount_->setValue(1000);amount_->setSuffix(tr(" ₽"));
        auto *form=new QFormLayout;form->addRow(tr("Пересчитать локально:"),amount_);root->addLayout(form);
        table_=new QTableWidget(0,3,this);
        table_->setHorizontalHeaderLabels({tr("Валюта"),tr("₽ за 1 единицу"),tr("На введённую сумму")});
        table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table_->verticalHeader()->hide();table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        root->addWidget(table_,1);
        info_=new QLabel(this);info_->setObjectName(QStringLiteral("ratesInfo"));
        info_->setTextFormat(Qt::PlainText);info_->setWordWrap(true);
        error_=new QLabel(this);error_->setObjectName(QStringLiteral("ratesError"));
        error_->setTextFormat(Qt::PlainText);error_->setWordWrap(true);
        root->addWidget(info_);root->addWidget(error_);
        auto *source=new QLabel(tr("<a href=\"https://www.exchangerate-api.com\">Rates By Exchange Rate API</a>"),this);
        source->setOpenExternalLinks(true);root->addWidget(source);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Close,this);
        refresh_=buttons->addButton(tr("Обновить курсы"),QDialogButtonBox::ActionRole);
        refresh_->setObjectName(QStringLiteral("ratesRefresh"));root->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(refresh_,&QPushButton::clicked,this,[this]{fetch();});
        connect(amount_,qOverload<double>(&QDoubleSpinBox::valueChanged),this,[this]{populate();});
        QString problem;
        if(loadCache(path_,rates_,problem)){source_=tr("локальный кэш");populate();}
        else info_->setText(tr("Сохранённых курсов нет. Нажмите «Обновить курсы», чтобы получить их."));
    }
private:
    // Пересчитывает таблицу на введённую сумму без нового запроса и показывает возраст курсов.
    void populate() {
        table_->setRowCount(0);
        const QLocale locale;
        for(const auto &code:Shown){
            if(!rates_.rublePerUnit.contains(code))continue;
            double v=0;
            if(!quote(rates_,code,amount_->value(),v))continue;
            const auto row=table_->rowCount();table_->insertRow(row);
            table_->setItem(row,0,new QTableWidgetItem(code));
            table_->setItem(row,1,new QTableWidgetItem(locale.toString(rates_.rublePerUnit.value(code),'f',4)));
            table_->setItem(row,2,new QTableWidgetItem(locale.toString(v,'f',2)));
        }
        if(rates_.usable()){
            const bool expired=!rates_.fresh();
            const auto quoteAge=rates_.asOf.secsTo(QDateTime::currentDateTimeUtc());
            info_->setText(tr("Источник: %1%2. Опубликовано: %3. Получено %4 назад.%5")
                .arg(source_,expired?tr(" (старше часа)"):QString(),stamp(rates_.asOf),prettyAge(rates_.fetched),
                     quoteAge>86400?tr(" Опубликованные курсы старше суток."):QString()));
        }
    }
    // Пропускает запрос при свежем кэше. При сетевой ошибке оставляет последние доступные курсы.
    void fetch() {
        if(rates_.fresh()){
            error_->setText(tr("Кэш ещё свежий (до 60 минут). Новый запрос не нужен."));return;
        }
        if(lastAttempt.isValid()&&lastAttempt.elapsed()<30000) {
            error_->setText(tr("Подождите 30 секунд между запросами."));return;
        }
        lastAttempt.start();
        error_->setText(tr("Получаем курсы по HTTPS…"));refresh_->setEnabled(false);
        QNetworkRequest req(url_);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::SameOriginRedirectPolicy);
        req.setRawHeader("Accept","application/json");
        req.setRawHeader("User-Agent","QtExpenseTracker/1.0 (educational project)");
        req.setTransferTimeout(timeout_+1000);
        auto *reply=manager_.get(req);
        reply->setReadBufferSize(ResponseCap+1);
        auto *timeout=new QTimer(reply);timeout->setSingleShot(true);
        connect(timeout,&QTimer::timeout,reply,[reply]{reply->setProperty("hardTimeout",true);reply->abort();});
        timeout->start(timeout_);
        connect(reply,&QNetworkReply::downloadProgress,reply,[reply](qint64 loaded,qint64 total){
            if(loaded>ResponseCap||total>ResponseCap){reply->setProperty("oversize",true);reply->abort();}
        });
        connect(reply,&QNetworkReply::finished,this,[this,reply,timeout]{
            timeout->stop();reply->deleteLater();refresh_->setEnabled(true);
            const auto code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const auto bytes=reply->isOpen()?reply->read(ResponseCap+1):QByteArray();
            QString reason;Rates next;
            if(reply->property("oversize").toBool()||bytes.size()>ResponseCap)reason=tr("Ответ слишком большой.");
            else if(reply->property("hardTimeout").toBool()||reply->error()==QNetworkReply::TimeoutError)reason=tr("Истекло время ожидания.");
            else if(code==429)reason=tr("Сервис ограничил частоту запросов (HTTP 429).");
            else if(code>0&&code!=200)reason=tr("Ошибка сервиса (HTTP %1).").arg(code);
            else if(reply->error()!=QNetworkReply::NoError)reason=tr("Сеть недоступна: %1").arg(reply->errorString().left(160));
            else if(parseApi(bytes,QDateTime::currentDateTimeUtc(),next,reason)){
                rates_=std::move(next);source_=tr("сеть");populate();
                QString io;
                error_->setText(saveCache(path_,rates_,io)?tr("Курсы обновлены и сохранены."):tr("Курсы показаны, но кэш не сохранён: %1").arg(io));
                return;
            }
            if(rates_.usable()){
                populate();
                error_->setText(tr("%1 Показаны последние доступные курсы.").arg(reason));
            } else error_->setText(tr("%1 Сохранённых курсов нет.").arg(reason));
        });
    }
    QString path_;
    QUrl url_;
    int timeout_;
    QNetworkAccessManager manager_;
    Rates rates_;
    QString source_;
    QDoubleSpinBox *amount_;
    QLabel *info_,*error_;
    QTableWidget *table_;
    QPushButton *refresh_;
};
}

void showExpenseRates(QWidget *parent){
    RatesDialog dialog(parent);
    dialog.exec();
}
