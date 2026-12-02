/**
 * @file mainwindow.cpp
 * @brief 纯 QObject 后端实现：串口、MIDI、映射、回放、录制与 OCF 转换。
 */

#include "mainwindow.h"

#include "midiparser.h"
#include "ocffile.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QKeyEvent>
#include <QPointer>
#include <QProcess>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QSet>
#include <QStandardPaths>
#include <QStringConverter>
#include <QTextStream>
#include <QUrl>
#include <QVariantMap>
#include <QtConcurrent>

MainWindow::MainWindow(QObject *parent)
    : QObject(parent)
    , m_serial(new SerialClient(this))
    , m_aggregator(new KeyStateAggregator(m_serial, this))
    , m_midiIn(new MidiInputDevice(this))
    , m_player(new MidiPlayer(this))
    , m_keyHeld(KeyMapping::kMaxChannelCount, false)
{
    m_player->setMapping(&m_mapping);
    m_aggregator->setWindowMs(KeyStateAggregator::kDefaultWindowMs);
    m_aggregator->setChannelLimit(m_mapping.channelCount());

    loadSettings();
    refreshMidiDevices();

    m_scanTimer.setInterval(1200);
    connect(&m_scanTimer, &QTimer::timeout, this, &MainWindow::scanForBoard);
    m_scanTimer.start();

    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() { saveSettings(); });

    connect(m_serial, &SerialClient::bytesReceived, this, &MainWindow::onSerialBytes);
    connect(m_serial, &SerialClient::errorOccurred, this, &MainWindow::onSerialError);
    connect(m_serial, &SerialClient::connectionChanged,
            this, &MainWindow::onSerialConnectionChanged);

    connect(m_aggregator, &KeyStateAggregator::snapshotSent,
            this, &MainWindow::onSnapshotSent);

    connect(m_serial, &SerialClient::ackReceived,
            m_aggregator, &KeyStateAggregator::onAckReceived);
    connect(m_aggregator, &KeyStateAggregator::frameAcked,
            this, &MainWindow::onFrameAcked);
    connect(m_aggregator, &KeyStateAggregator::frameRejected,
            this, &MainWindow::onFrameRejected);
    connect(m_aggregator, &KeyStateAggregator::retryScheduled,
            this, &MainWindow::onFrameRetry);
    connect(m_aggregator, &KeyStateAggregator::transmissionFailed,
            this, &MainWindow::onTransmissionFailed);

    connect(m_midiIn, &MidiInputDevice::noteOn, this, &MainWindow::onLiveNoteOn);
    connect(m_midiIn, &MidiInputDevice::noteOff, this, &MainWindow::onLiveNoteOff);
    connect(m_midiIn, &MidiInputDevice::errorOccurred, this, &MainWindow::onSerialError);

    connect(m_player, &MidiPlayer::channelCommand, this, &MainWindow::onChannelCommand);
    connect(m_player, &MidiPlayer::bitmapCommand, this, &MainWindow::onBitmapCommand);
    connect(m_player, &MidiPlayer::unmappedNote, this, &MainWindow::onUnmappedNote);
    connect(m_player, &MidiPlayer::finished, this, &MainWindow::onPlayerFinished);
    connect(m_player, &MidiPlayer::stopped, this, [this]() { emit playbackStateChanged(); });
    connect(m_player, &MidiPlayer::positionChanged, this, &MainWindow::onPositionChanged);

    appendLog(QStringLiteral(
        "QML 后端已就绪：短窗聚合 %1 ms → @ST 位图帧；默认映射 C3(48) 起。")
                  .arg(KeyStateAggregator::kDefaultWindowMs));
}

MainWindow::~MainWindow()
{
    saveSettings();
    m_player->stop();
    m_midiIn->closeDevice();
    if (m_serial->isOpen()) {
        m_aggregator->allOffFlush();
        m_serial->closePort();
    }
}

bool MainWindow::serialConnected() const
{
    return m_serial->isOpen();
}

QString MainWindow::serialStatus() const
{
    return m_serial->isOpen() ? QStringLiteral("已连接") : QStringLiteral("未连接");
}

bool MainWindow::midiInputOpen() const
{
    return m_midiIn->isOpen();
}

bool MainWindow::playing() const
{
    return m_player->isPlaying() && !m_player->isPaused();
}

bool MainWindow::paused() const
{
    return m_player->isPaused();
}

QVariantList MainWindow::mappingRows() const
{
    QVariantList rows;
    for (const PitchMapEntry &entry : m_mapping.entries()) {
        QVariantMap row;
        row.insert(QStringLiteral("channel"), entry.channel);
        row.insert(QStringLiteral("board"), KeyMapping::boardNameForChannel(entry.channel));
        row.insert(QStringLiteral("midiNote"), entry.midiNote);
        row.insert(QStringLiteral("noteName"), entry.noteName);
        rows.push_back(row);
    }
    return rows;
}

qint64 MainWindow::livePositionMs() const
{
    if (m_player && (m_player->isPlaying() || m_player->isPaused())) {
        return m_player->positionMs();
    }
    return m_positionMs;
}

QString MainWindow::settingsFilePath(bool forWrite) const
{
    const QString besideExe = QDir(QCoreApplication::applicationDirPath())
                                  .filePath(QStringLiteral("setting.txt"));
    if (!forWrite) {
        if (QFileInfo::exists(besideExe)) {
            return besideExe;
        }
        const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
        return QDir(configDir).filePath(QStringLiteral("setting.txt"));
    }

    // 写入：优先程序目录；Program Files 等无写权限时回退到用户配置目录。
    {
        QFile probe(besideExe);
        if (probe.open(QIODevice::WriteOnly | QIODevice::Append)) {
            probe.close();
            return besideExe;
        }
    }
    const QString configDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(configDir);
    return QDir(configDir).filePath(QStringLiteral("setting.txt"));
}

void MainWindow::loadSettings()
{
    const QString path = settingsFilePath(false);
    QFile file(path);
    if (!file.exists() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return;
    }

    m_loadingSettings = true;
    QHash<QString, QString> kv;
    QTextStream in(&file);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    in.setEncoding(QStringConverter::Utf8);
#else
    in.setCodec("UTF-8");
#endif
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0) {
            continue;
        }
        kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    file.close();

    bool ok = false;
    const int channelCount = kv.value(QStringLiteral("ChannelCount")).toInt(&ok);
    if (ok && channelCount >= 1 && channelCount <= KeyMapping::kMaxChannelCount) {
        m_mapping.setChannelCount(channelCount);
        m_aggregator->setChannelLimit(channelCount);
    }

    const QStringList mapParts = kv.value(QStringLiteral("Mapping")).split(
        QLatin1Char(','), Qt::SkipEmptyParts);
    const int applyCount = qMin(m_mapping.channelCount(), mapParts.size());
    for (int i = 0; i < applyCount; ++i) {
        bool noteOk = false;
        const int note = mapParts[i].trimmed().toInt(&noteOk);
        if (noteOk && note >= 0 && note <= 127) {
            m_mapping.setChannelMidiNote(i + 1, note);
        }
    }

    const int baud = kv.value(QStringLiteral("BaudRate")).toInt(&ok);
    if (ok && baud > 0) {
        m_baudRate = baud;
    }

    const int tempo = kv.value(QStringLiteral("TempoPercent")).toInt(&ok);
    if (ok && tempo >= 25 && tempo <= 200) {
        m_tempoPercent = tempo;
        m_player->setTempoScale(tempo / 100.0);
    }

    const int winMs = kv.value(QStringLiteral("RecordWindowMs")).toInt(&ok);
    if (ok && winMs > 0) {
        m_recorder.setWindowMs(winMs);
    }
    const int debMs = kv.value(QStringLiteral("RecordDebounceMs")).toInt(&ok);
    if (ok && debMs >= 0) {
        m_recorder.setDebounceMs(debMs);
    }

    const QString virt = kv.value(QStringLiteral("VirtualPlayback")).trimmed().toLower();
    m_virtualPlayback = (virt == QLatin1String("1") || virt == QLatin1String("true")
                         || virt == QLatin1String("yes") || virt == QLatin1String("on"));

    const QString debug = kv.value(QStringLiteral("RemoteDebug")).trimmed().toLower();
    m_debugEnabled = (debug == QLatin1String("1") || debug == QLatin1String("true")
                      || debug == QLatin1String("yes") || debug == QLatin1String("on"));

    m_loadingSettings = false;

    emit channelCountChanged();
    emit mappingRowsChanged();
    emit serialStateChanged();
    emit remoteDebugChanged();
    emit playbackStateChanged();
    emit recordingChanged();
    emit virtualPlaybackChanged();
    appendLog(QStringLiteral("已加载设置：%1").arg(QDir::toNativeSeparators(path)));
}

void MainWindow::saveSettings() const
{
    if (m_loadingSettings) {
        return;
    }
    const QString path = settingsFilePath(true);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        return;
    }

    QStringList mapNotes;
    mapNotes.reserve(m_mapping.channelCount());
    for (int ch = 1; ch <= m_mapping.channelCount(); ++ch) {
        mapNotes.push_back(QString::number(m_mapping.midiNoteForChannel(ch)));
    }

    QTextStream out(&file);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    out.setEncoding(QStringConverter::Utf8);
#else
    out.setCodec("UTF-8");
#endif
    out << "# Organ Console settings (auto-saved)\n";
    out << "ChannelCount=" << m_mapping.channelCount() << '\n';
    out << "BaudRate=" << m_baudRate << '\n';
    out << "TempoPercent=" << m_tempoPercent << '\n';
    out << "RecordWindowMs=" << m_recorder.windowMs() << '\n';
    out << "RecordDebounceMs=" << m_recorder.debounceMs() << '\n';
    out << "VirtualPlayback=" << (m_virtualPlayback ? 1 : 0) << '\n';
    out << "RemoteDebug=" << (m_debugEnabled ? 1 : 0) << '\n';
    out << "Mapping=" << mapNotes.join(QLatin1Char(',')) << '\n';
    file.close();
}

void MainWindow::rebuildWaterfallNotes()
{
    QVariantList notes;
    if (m_controlIsOcf) {
        QVector<qint64> startMs(KeyMapping::kMaxChannelCount + 1, -1);
        quint32 prev = 0;
        auto closeChannel = [&](int channel, qint64 endMs) {
            if (channel < 1 || channel > KeyMapping::kMaxChannelCount) {
                return;
            }
            if (startMs[channel] < 0) {
                return;
            }
            const qint64 start = startMs[channel];
            startMs[channel] = -1;
            if (channel > m_mapping.channelCount()) {
                return;
            }
            QVariantMap row;
            row.insert(QStringLiteral("channel"), channel);
            row.insert(QStringLiteral("startMs"), start);
            row.insert(QStringLiteral("endMs"), qMax(start + 18, endMs));
            row.insert(QStringLiteral("midiNote"), m_mapping.midiNoteForChannel(channel));
            notes.push_back(row);
        };

        for (const OcfFrame &frame : m_controlFrames) {
            const qint64 t = static_cast<qint64>(frame.timeMs);
            const quint32 cur = frame.bitmap;
            for (int ch = 1; ch <= KeyMapping::kMaxChannelCount; ++ch) {
                const quint32 mask = 1u << (ch - 1);
                const bool wasOn = (prev & mask) != 0;
                const bool nowOn = (cur & mask) != 0;
                if (!wasOn && nowOn) {
                    startMs[ch] = t;
                } else if (wasOn && !nowOn) {
                    closeChannel(ch, t);
                }
            }
            prev = cur;
        }
        for (int ch = 1; ch <= KeyMapping::kMaxChannelCount; ++ch) {
            closeChannel(ch, m_durationMs);
        }
    } else {
        QHash<int, QVector<qint64>> openStarts;
        for (const MidiNoteEvent &ev : m_controlEvents) {
            if (ev.type == MidiEventType::NoteOn) {
                openStarts[ev.midiNote].push_back(ev.timeMs);
                continue;
            }
            auto it = openStarts.find(ev.midiNote);
            if (it == openStarts.end() || it->isEmpty()) {
                continue;
            }
            const qint64 start = it->takeFirst();
            const auto channel = m_mapping.channelForMidiNote(ev.midiNote);
            if (!channel.has_value()) {
                continue;
            }
            QVariantMap row;
            row.insert(QStringLiteral("channel"), *channel);
            row.insert(QStringLiteral("startMs"), start);
            row.insert(QStringLiteral("endMs"), qMax(start + 18, ev.timeMs));
            row.insert(QStringLiteral("midiNote"), ev.midiNote);
            notes.push_back(row);
        }
        for (auto it = openStarts.begin(); it != openStarts.end(); ++it) {
            const auto channel = m_mapping.channelForMidiNote(it.key());
            if (!channel.has_value()) {
                continue;
            }
            for (qint64 start : it.value()) {
                QVariantMap row;
                row.insert(QStringLiteral("channel"), *channel);
                row.insert(QStringLiteral("startMs"), start);
                row.insert(QStringLiteral("endMs"), qMax(start + 18, m_durationMs));
                row.insert(QStringLiteral("midiNote"), it.key());
                notes.push_back(row);
            }
        }
    }

    m_waterfallNotes = notes;
    emit waterfallNotesChanged();
}

void MainWindow::refreshSerialPorts()
{
    if (m_serial->isOpen()) {
        appendLog(QStringLiteral("主板已连接 %1，无需重新扫描。").arg(m_linkPort));
        return;
    }
    if (m_probeBusy) {
        appendLog(QStringLiteral("正在探测串口，请稍候…"));
        return;
    }
    m_probeQueue.clear();
    appendLog(QStringLiteral("重新扫描串口…"));
    scanForBoard();
}

void MainWindow::setRemoteDebug(bool enabled)
{
    if (m_debugEnabled == enabled) {
        return;
    }
    m_debugEnabled = enabled;
    if (m_serial->isOpen()) {
        m_serial->sendRemoteDebug(enabled);
    }
    appendLog(enabled ? QStringLiteral("调试回报：开（主板回传 STATUS/CAN/KEY）")
                      : QStringLiteral("调试回报：关（仅指令下发）"));
    emit remoteDebugChanged();
    saveSettings();
}

void MainWindow::refreshMidiInputs()
{
    refreshMidiDevices();
}

void MainWindow::toggleMidiInput(int deviceIndex)
{
    if (m_midiIn->isOpen()) {
        m_midiIn->closeDevice();
        if (m_recorder.isRecording()) {
            m_recorder.releaseOpenNotes();
        }
        if (m_serial->isOpen()) {
            m_aggregator->allOffFlush();
        } else {
            m_aggregator->resetLocal();
        }
        clearActiveChannels();
        appendLog(QStringLiteral("MIDI 输入已关闭，并刷出全关位图。"));
        emit midiInputStateChanged();
        return;
    }

    if (deviceIndex < 0 || deviceIndex >= m_midiDevices.size()) {
        appendLog(QStringLiteral("请选择一个可用的 MIDI 输入设备。"));
        return;
    }
    if (m_midiIn->openDevice(deviceIndex)) {
        appendLog(m_serial->isOpen()
                      ? QStringLiteral("已打开 MIDI：%1").arg(m_midiDevices.at(deviceIndex))
                      : QStringLiteral("已打开 MIDI：%1（主板未连接，仅本地监听）")
                            .arg(m_midiDevices.at(deviceIndex)));
    }
    emit midiInputStateChanged();
}

void MainWindow::setVirtualPlayback(bool enabled)
{
    if (m_virtualPlayback == enabled) {
        return;
    }
    m_virtualPlayback = enabled;
    emit virtualPlaybackChanged();
    appendLog(enabled ? QStringLiteral("虚拟演奏：开（可不连串口，仅瀑布流预览）")
                      : QStringLiteral("虚拟演奏：关"));
    saveSettings();
}

void MainWindow::clearAll()
{
    m_player->stop();
    if (m_recorder.isRecording()) {
        m_recorder.releaseOpenNotes();
    }
    releaseHeldKeys();
    if (m_serial->isOpen()) {
        m_aggregator->allOffFlush();
    } else {
        m_aggregator->resetLocal();
    }
    clearActiveChannels();
    m_lastMidiEvent.clear();
    m_positionMs = 0;
    emit lastMidiEventChanged();
    emit playbackPositionChanged();
    emit playbackStateChanged();
    appendLog(QStringLiteral("已清零：停止播放、松开按键、刷新全关位图。"));
}

void MainWindow::play()
{
    if (m_currentFile.isEmpty()) {
        appendLog(QStringLiteral("请先载入 MIDI 或 OCF 文件。"));
        return;
    }
    if (!m_serial->isOpen() && !m_virtualPlayback) {
        appendLog(QStringLiteral("请先连接主板，或勾选「虚拟演奏」。"));
        return;
    }
    m_player->play();
    emit playbackStateChanged();
    appendLog(m_virtualPlayback && !m_serial->isOpen()
                  ? QStringLiteral("开始虚拟演奏（瀑布流预览）。")
                  : QStringLiteral("开始自动演奏。"));
}

void MainWindow::pause()
{
    m_player->pause();
    emit playbackStateChanged();
}

void MainWindow::stop()
{
    m_player->stop();
    if (m_serial->isOpen()) {
        m_aggregator->allOffFlush();
    } else {
        m_aggregator->resetLocal();
    }
    clearActiveChannels();
    m_positionMs = 0;
    emit playbackPositionChanged();
    emit playbackStateChanged();
}

void MainWindow::setTempo(int percent)
{
    percent = qBound(25, percent, 200);
    m_tempoPercent = percent;
    m_player->setTempoScale(percent / 100.0);
    emit playbackStateChanged();
    saveSettings();
}

void MainWindow::pressChannel(int channel)
{
    onDirectPressed(channel);
}

void MainWindow::releaseChannel(int channel)
{
    onDirectReleased(channel);
}

void MainWindow::allOff()
{
    m_recorder.releaseOpenNotes();
    if (m_serial->isOpen()) {
        m_aggregator->allOffFlush();
    } else {
        m_aggregator->resetLocal();
    }
    clearActiveChannels();
    appendLog(QStringLiteral("已发送全关位图。"));
}

QString MainWindow::setMappingNote(int channel, int midiNote)
{
    if (channel < 1 || channel > m_mapping.channelCount() || midiNote < 0 || midiNote > 127) {
        return QStringLiteral("通道或 MIDI 音高超出范围。");
    }
    for (int other = 1; other <= m_mapping.channelCount(); ++other) {
        if (other != channel && m_mapping.midiNoteForChannel(other) == midiNote) {
            return QStringLiteral("MIDI 音高 %1 已分配给通道 %2。").arg(midiNote).arg(other);
        }
    }
    m_mapping.setChannelMidiNote(channel, midiNote);
    notifyMappingChanged();
    saveSettings();
    return QString();
}

void MainWindow::resetMapping()
{
    onResetMapping();
}

void MainWindow::notifyMappingChanged()
{
    emit mappingRowsChanged();
    rebuildWaterfallNotes();
}

void MainWindow::activateMode(int modeIndex)
{
    if (modeIndex < -1 || modeIndex > 2 || modeIndex == m_activeMode) {
        return;
    }
    m_activeMode = modeIndex;
    onModeTabChanged(modeIndex);
}

void MainWindow::scanForBoard()
{
    const auto ports = QSerialPortInfo::availablePorts();
    if (m_serial->isOpen()) {
        bool present = false;
        for (const QSerialPortInfo &info : ports) {
            if (info.portName() == m_linkPort) {
                present = true;
                break;
            }
        }
        if (!present) {
            m_aggregator->allOffFlush();
            m_serial->closePort();
            m_aggregator->resetLocal();
            m_linkPort.clear();
            appendLog(QStringLiteral("主板串口已断开，继续自动查找。"));
        }
        return;
    }
    if (m_probeBusy) {
        return;
    }
    if (m_probeQueue.isEmpty()) {
        for (const QSerialPortInfo &info : ports) {
            if (info.hasVendorIdentifier()) {
                m_probeQueue.push_back(info.portName());
            }
        }
    }
    if (m_probeQueue.isEmpty()) {
        return;
    }

    const QString name = m_probeQueue.takeFirst();
    const int baud = m_baudRate;
    m_probeBusy = true;
    QPointer<MainWindow> self(this);
    QtConcurrent::run([name, baud]() {
        bool matched = false;
        QSerialPort port;
        port.setPortName(name);
        port.setBaudRate(baud);
        port.setDataBits(QSerialPort::Data8);
        port.setParity(QSerialPort::NoParity);
        port.setStopBits(QSerialPort::OneStop);
        port.setFlowControl(QSerialPort::NoFlowControl);
        if (port.open(QIODevice::ReadWrite)) {
            port.write("PING\n");
            port.flush();
            QByteArray buffer;
            const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + 220;
            while (QDateTime::currentMSecsSinceEpoch() < deadline) {
                if (port.waitForReadyRead(40)) {
                    buffer.append(port.readAll());
                }
                if (buffer.contains("PONG ORGAN")) {
                    matched = true;
                    break;
                }
            }
            port.close();
        }
        return matched;
    }).then(this, [self, name](bool matched) {
        if (self) {
            self->onProbeFinished(name, matched);
        }
    });
}

void MainWindow::onProbeFinished(const QString &portName, bool matched)
{
    m_probeBusy = false;
    if (!matched || m_serial->isOpen()) {
        return;
    }
    m_probeQueue.clear();
    if (!m_serial->openPort(portName, m_baudRate)) {
        appendLog(QStringLiteral("主板已应答，但打开 %1 失败。").arg(portName));
        return;
    }
    m_linkPort = portName;
    m_aggregator->resetLocal();
    m_serial->sendRemoteDebug(m_debugEnabled);
    appendLog(QStringLiteral("已自动连接主板 %1，波特率 %2。").arg(portName).arg(m_baudRate));
}

void MainWindow::setBaudRate(int baudRate)
{
    if (baudRate <= 0 || baudRate == m_baudRate) {
        return;
    }
    m_baudRate = baudRate;
    m_probeQueue.clear();
    if (m_serial->isOpen()) {
        m_aggregator->allOffFlush();
        m_serial->closePort();
        m_linkPort.clear();
        appendLog(QStringLiteral("波特率改为 %1，正在重新查找主板。").arg(m_baudRate));
    } else {
        appendLog(QStringLiteral("波特率改为 %1。").arg(m_baudRate));
    }
    emit serialStateChanged();
    saveSettings();
    if (!m_serial->isOpen() && !m_probeBusy) {
        QTimer::singleShot(0, this, &MainWindow::scanForBoard);
    }
}

void MainWindow::onSerialBytes(const QString &text)
{
    if (!m_debugEnabled) {
        return;
    }
    const QString t = text.trimmed();
    if (!t.isEmpty()) {
        appendLog(QStringLiteral("[RX] %1").arg(t));
    }
}

void MainWindow::onSerialError(const QString &text)
{
    appendLog(QStringLiteral("错误：%1").arg(text));
}

void MainWindow::onSerialConnectionChanged(bool connected)
{
    if (!connected) {
        m_aggregator->resetLocal();
        clearActiveChannels();
    }
    // 已连接时只需低频探测拔线；未连接时加快自动握手。
    m_scanTimer.setInterval(connected ? 4000 : 1200);
    emit serialStateChanged();
}

void MainWindow::onModeTabChanged(int index)
{
    Q_UNUSED(index);
    m_player->stop();
    if (m_midiIn->isOpen()) {
        m_midiIn->closeDevice();
    }
    if (m_recorder.isRecording()) {
        m_recorder.releaseOpenNotes();
    }
    releaseHeldKeys();
    if (m_serial->isOpen()) {
        m_aggregator->allOffFlush();
    } else {
        m_aggregator->resetLocal();
    }
    clearActiveChannels();
    m_positionMs = 0;
    emit midiInputStateChanged();
    emit playbackPositionChanged();
    emit playbackStateChanged();
    appendLog(QStringLiteral("已切换页面，并刷出全关位图。"));
}

void MainWindow::refreshMidiDevices()
{
    m_midiDevices = m_midiIn->listDevices();
    appendLog(QStringLiteral("MIDI 输入设备：%1 个。").arg(m_midiDevices.size()));
    emit midiInputStateChanged();
}

void MainWindow::onLiveNoteOn(int midiNote, int velocity)
{
    updateLastMidiEvent(midiNote, velocity, true);
    m_recorder.note(midiNote, true, velocity);
    const auto ch = m_mapping.channelForMidiNote(midiNote);
    if (!ch.has_value()) {
        onUnmappedNote(midiNote, true);
        return;
    }
    sendChannel(*ch, true);
}

void MainWindow::onLiveNoteOff(int midiNote, int velocity)
{
    Q_UNUSED(velocity);
    updateLastMidiEvent(midiNote, 0, false);
    m_recorder.note(midiNote, false, 0);
    const auto ch = m_mapping.channelForMidiNote(midiNote);
    if (!ch.has_value()) {
        return;
    }
    sendChannel(*ch, false);
}

bool MainWindow::loadControlFile(const QUrl &url)
{
    const QString path = localPathFromUrl(url);
    if (path.isEmpty()) {
        appendLog(QStringLiteral("未选择文件。"));
        return false;
    }
    return loadControlFilePath(path);
}

bool MainWindow::loadControlFilePath(const QString &path)
{
    if (QFileInfo(path).suffix().compare(QStringLiteral("ocf"), Qt::CaseInsensitive) == 0) {
        OcfData data;
        QString error;
        if (!OcfFile::readFile(path, data, error)) {
            appendLog(QStringLiteral("OCF 读取失败：%1").arg(error));
            return false;
        }
        m_player->stop();
        m_player->setFrames(data.frames, static_cast<qint64>(data.durationMs));
        clearActiveChannels();
        m_controlIsOcf = true;
        m_controlFrames = data.frames;
        m_controlEvents.clear();
        m_durationMs = static_cast<qint64>(data.durationMs);
        const int span = static_cast<int>(data.rangeEnd) - static_cast<int>(data.rangeStart) + 1;
        if (span > m_mapping.channelCount()) {
            appendLog(QStringLiteral("OCF 映射了 %1 个音高，当前键位数为 %2，超出的高位不会驱动。")
                          .arg(span)
                          .arg(m_mapping.channelCount()));
        }
        m_positionMs = 0;
        m_currentFile = path;
        rebuildWaterfallNotes();
        appendLog(QStringLiteral("已加载 OCF v%1：%2 条位图记录，%3 ms，CRC32 通过。")
                      .arg(data.version).arg(data.frames.size()).arg(data.durationMs));
        emit fileStateChanged();
        emit playbackPositionChanged();
        emit playbackStateChanged();
        return true;
    }

    const MidiParseResult r = MidiParser::parseFile(path);
    if (!r.ok) {
        appendLog(QStringLiteral("MIDI 解析失败：%1").arg(r.error));
        return false;
    }
    m_player->stop();
    m_player->setEvents(r.events);
    clearActiveChannels();
    m_controlIsOcf = false;
    m_controlEvents = r.events;
    m_controlFrames.clear();
    m_durationMs = r.durationMs;
    m_positionMs = 0;
    m_currentFile = path;
    rebuildWaterfallNotes();

    int mapped = 0;
    int unmapped = 0;
    QSet<int> seen;
    for (const MidiNoteEvent &ev : r.events) {
        if (ev.type != MidiEventType::NoteOn || seen.contains(ev.midiNote)) {
            continue;
        }
        seen.insert(ev.midiNote);
        if (m_mapping.channelForMidiNote(ev.midiNote).has_value()) {
            ++mapped;
        } else {
            ++unmapped;
        }
    }
    appendLog(QStringLiteral("已加载 Format=%1 Tracks=%2 事件=%3 时长=%4 映射内音高%5/外%6")
                  .arg(r.format).arg(r.trackCount).arg(r.events.size())
                  .arg(formatMs(r.durationMs)).arg(mapped).arg(unmapped));
    emit fileStateChanged();
    emit playbackPositionChanged();
    emit playbackStateChanged();
    return true;
}

void MainWindow::convertMidiToOcf(const QUrl &inputUrl, const QString &mappingMode,
                                  int rangeStart, int rangeEnd, int windowMs)
{
    const QString inputPath = localPathFromUrl(inputUrl);
    if (inputPath.isEmpty()) {
        appendLog(QStringLiteral("未选择要转换的 MIDI 文件。"));
        emit conversionFinished(false, QString(), QStringLiteral("未选择 MIDI 文件。"));
        return;
    }
    startOcfConversion(inputPath, mappingMode, rangeStart, rangeEnd, windowMs);
}

void MainWindow::startOcfConversion(const QString &inputPath, const QString &mappingMode,
                                    int low, int high, int windowMs)
{
    const int span = high - low + 1;
    if (high < low || span > KeyMapping::kMaxChannelCount || span > m_mapping.channelCount()) {
        const QString error = QStringLiteral("范围首尾均包含，必须从低到高，且不超过当前键位数 %1（最多 32）。")
                                  .arg(m_mapping.channelCount());
        appendLog(QStringLiteral("映射范围无效：%1").arg(error));
        emit conversionFinished(false, QString(), error);
        return;
    }
    if (windowMs < 1 || windowMs > 65535) {
        const QString error = QStringLiteral("聚合窗必须在 1..65535 ms 之间。");
        appendLog(error);
        emit conversionFinished(false, QString(), error);
        return;
    }

    QString executable = QStandardPaths::findExecutable(QStringLiteral("python"));
    QStringList processArgs;
    if (executable.isEmpty()) {
        executable = QStandardPaths::findExecutable(QStringLiteral("python3"));
    }
    if (executable.isEmpty()) {
        executable = QStandardPaths::findExecutable(QStringLiteral("py"));
        if (!executable.isEmpty()) {
            processArgs.push_back(QStringLiteral("-3"));
        }
    }
    if (executable.isEmpty()) {
        const QString error = QStringLiteral("转换脚本已嵌入软件，但运行时需要 Python 3。"
                                             "请安装 Python 3 并将 python 或 py 加入 PATH。");
        appendLog(error);
        emit conversionFinished(false, QString(), error);
        return;
    }

    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!QDir().mkpath(appData)) {
        const QString error = QStringLiteral("无法创建应用数据目录：%1").arg(appData);
        appendLog(error);
        emit conversionFinished(false, QString(), error);
        return;
    }
    QFile embedded(QStringLiteral(":/tools/midi_to_ocf.py"));
    if (!embedded.open(QIODevice::ReadOnly)) {
        const QString error = QStringLiteral("无法读取软件内置的 Python 转换脚本。");
        appendLog(error);
        emit conversionFinished(false, QString(), error);
        return;
    }
    const QString scriptPath = QDir(appData).filePath(QStringLiteral("midi_to_ocf.py"));
    QFile script(scriptPath);
    const QByteArray scriptBytes = embedded.readAll();
    if (!script.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || script.write(scriptBytes) != scriptBytes.size()) {
        const QString error = QStringLiteral("无法写入 Python 转换脚本：%1").arg(scriptPath);
        appendLog(error);
        emit conversionFinished(false, QString(), error);
        return;
    }
    script.close();

    const QFileInfo inputInfo(inputPath);
    const QString outputDir = QDir(inputInfo.absolutePath()).filePath(QStringLiteral("converted"));
    if (!QDir().mkpath(outputDir)) {
        appendLog(QStringLiteral("无法创建输出目录：%1").arg(outputDir));
        emit conversionFinished(false, QString(), outputDir);
        return;
    }
    const QString outputPath = QDir(outputDir).filePath(
        inputInfo.completeBaseName() + QStringLiteral(".ocf"));
    processArgs << scriptPath << inputPath
                << QStringLiteral("--mapping") << mappingMode
                << QStringLiteral("--range-start") << QString::number(low)
                << QStringLiteral("--range-end") << QString::number(high)
                << QStringLiteral("--window-ms") << QString::number(windowMs)
                << QStringLiteral("--output") << outputPath;

    auto *process = new QProcess(this);
    m_converterProcess = process;
    m_lastOcfPath.clear();
    connect(process, &QProcess::finished, this,
            [this, process, outputPath](int exitCode, QProcess::ExitStatus status) {
        const QString stdoutText = QString::fromLocal8Bit(process->readAllStandardOutput()).trimmed();
        const QString stderrText = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
        if (m_converterProcess != process) {
            process->deleteLater();
            return;
        }
        m_converterProcess = nullptr;
        process->deleteLater();
        if (status != QProcess::NormalExit || exitCode != 0) {
            const QString error = stderrText.isEmpty() ? stdoutText : stderrText;
            appendLog(QStringLiteral("MIDI 转换失败：%1").arg(error));
            emit conversionStateChanged();
            emit conversionFinished(false, outputPath, error);
            return;
        }
        appendLog(stdoutText.isEmpty() ? QStringLiteral("OCF 转换完成：%1").arg(outputPath)
                                       : stdoutText);
        OcfData data;
        QString error;
        if (!OcfFile::readFile(outputPath, data, error)) {
            appendLog(QStringLiteral("OCF 校验失败：%1").arg(error));
            emit conversionStateChanged();
            emit conversionFinished(false, outputPath, error);
            return;
        }
        m_lastOcfPath = outputPath;
        loadControlFilePath(outputPath);
        emit conversionStateChanged();
        emit conversionFinished(true, outputPath, QString());
    });
    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || m_converterProcess != process) {
            return;
        }
        const QString message = process->errorString();
        m_converterProcess = nullptr;
        process->deleteLater();
        appendLog(QStringLiteral("Python 启动失败：%1").arg(message));
        emit conversionStateChanged();
        emit conversionFinished(false, QString(), message);
    });
    process->start(executable, processArgs);
    emit conversionStateChanged();
    appendLog(QStringLiteral("开始转换 MIDI→OCF…"));
}

QString MainWindow::readOcfText(const QString &path)
{
    if (path.isEmpty()) {
        return QStringLiteral("未指定 OCF 文件。");
    }
    OcfData data;
    QString error;
    if (!OcfFile::readFile(path, data, error)) {
        return QStringLiteral("OCF 解析失败：%1").arg(error);
    }
    return OcfFile::toText(data, path);
}

QString MainWindow::readOcfFile(const QUrl &url)
{
    return readOcfText(localPathFromUrl(url));
}

void MainWindow::onChannelCommand(int channel, bool on)
{
    sendChannel(channel, on);
}

void MainWindow::onBitmapCommand(quint32 bitmap)
{
    const int count = m_mapping.channelCount();
    const quint32 mask = count >= 32 ? 0xFFFFFFFFu : ((1u << count) - 1u);
    const quint32 next = bitmap & mask;
    m_aggregator->setBitmapAndFlush(next);
    if (m_activeChannels != next) {
        m_activeChannels = next;
        emit activeChannelsChanged();
    }
}

void MainWindow::onUnmappedNote(int midiNote, bool on)
{
    // 演奏热路径：未映射音高可能极密，仅调试时写日志，避免拖垮 QML。
    if (on && m_debugEnabled) {
        appendLog(QStringLiteral("未映射音高 %1 (%2)")
                      .arg(midiNote)
                      .arg(KeyMapping::midiNoteToName(midiNote)));
    }
}

void MainWindow::onPlayerFinished()
{
    if (m_serial->isOpen()) {
        m_aggregator->allOffFlush();
    } else {
        m_aggregator->resetLocal();
    }
    clearActiveChannels();
    emit playbackStateChanged();
    appendLog(QStringLiteral("自动演奏结束。"));
}

void MainWindow::onPositionChanged(qint64 ms)
{
    m_positionMs = ms;
    emit playbackPositionChanged();
}

void MainWindow::onDirectPressed(int channel)
{
    const int note = m_mapping.midiNoteForChannel(channel);
    if (note >= 0) {
        m_recorder.note(note, true, 100);
    }
    sendChannel(channel, true);
}

void MainWindow::onDirectReleased(int channel)
{
    const int note = m_mapping.midiNoteForChannel(channel);
    if (note >= 0) {
        m_recorder.note(note, false, 0);
    }
    sendChannel(channel, false);
}

void MainWindow::onAllOffClicked()
{
    allOff();
}

void MainWindow::onSnapshotSent(quint32 bitmap, quint16 seq)
{
    if (!m_debugEnabled) {
        return;
    }
    appendLog(QStringLiteral("[TX] @ST seq=%1 bitmap=0x%2")
                  .arg(seq, 4, 16, QLatin1Char('0'))
                  .arg(bitmap, 8, 16, QLatin1Char('0')));
}

void MainWindow::onFrameAcked(quint16 seq)
{
    if (m_debugEnabled) {
        appendLog(QStringLiteral("[ACK] @ST seq=%1 已确认")
                      .arg(seq, 4, 16, QLatin1Char('0')));
    }
}

void MainWindow::onFrameRejected(quint16 seq, int code)
{
    appendLog(QStringLiteral("主板拒绝 @ST seq=%1，code=%2")
                  .arg(seq, 4, 16, QLatin1Char('0'))
                  .arg(code));
}

void MainWindow::onFrameRetry(quint16 seq, int attempt)
{
    appendLog(QStringLiteral("串口帧重发 @ST seq=%1（第 %2 次）")
                  .arg(seq, 4, 16, QLatin1Char('0'))
                  .arg(attempt));
}

void MainWindow::onTransmissionFailed(quint16 seq, quint32 bitmap)
{
    appendLog(QStringLiteral("串口帧最终未确认：seq=%1 bitmap=0x%2；请检查主板/串口。")
                  .arg(seq, 4, 16, QLatin1Char('0'))
                  .arg(bitmap, 8, 16, QLatin1Char('0')));
}

void MainWindow::onResetMapping()
{
    m_mapping.resetToDefault(KeyMapping::kDefaultBaseNote);
    notifyMappingChanged();
    saveSettings();
}

bool MainWindow::sendChannel(int channel, bool on)
{
    highlightChannel(channel, on);
    if (!m_serial->isOpen()) {
        // 虚拟演奏/本地监听：只驱动界面，不往串口发。
        if (m_virtualPlayback || m_midiIn->isOpen()) {
            return true;
        }
        appendLog(QStringLiteral("未开串口，忽略通道 %1").arg(channel));
        return false;
    }
    /* 短窗聚合：不逐键发 ON/OFF，窗满后发一张完整位图 */
    m_aggregator->setChannel(channel, on);
    return true;
}

void MainWindow::highlightChannel(int channel, bool on)
{
    if (channel < 1 || channel > KeyMapping::kMaxChannelCount) {
        return;
    }

    const quint32 mask = 1u << (channel - 1);
    const quint32 before = m_activeChannels;
    if (on) {
        m_activeChannels |= mask;
    } else {
        m_activeChannels &= ~mask;
    }
    if (m_activeChannels != before) {
        emit activeChannelsChanged();
    }
}

void MainWindow::clearActiveChannels()
{
    if (m_activeChannels == 0) {
        return;
    }
    m_activeChannels = 0;
    emit activeChannelsChanged();
}

void MainWindow::updateLastMidiEvent(int midiNote, int velocity, bool on)
{
    QVariantMap event;
    event.insert(QStringLiteral("note"), midiNote);
    event.insert(QStringLiteral("name"), KeyMapping::midiNoteToName(midiNote));
    event.insert(QStringLiteral("velocity"), on ? qBound(1, velocity, 127) : 0);
    event.insert(QStringLiteral("on"), on);
    const auto channel = m_mapping.channelForMidiNote(midiNote);
    event.insert(QStringLiteral("channel"), channel.has_value() ? *channel : 0);
    m_lastMidiEvent = event;
    emit lastMidiEventChanged();
}

void MainWindow::appendLog(const QString &text)
{
    m_logs.push_back(text);
    while (m_logs.size() > 300) {
        m_logs.pop_front();
    }
    // 合并短时间内多次日志刷新，避免 QML ListView 整表重建造成卡顿。
    if (m_logNotifyPending) {
        return;
    }
    m_logNotifyPending = true;
    QTimer::singleShot(80, this, [this]() {
        m_logNotifyPending = false;
        emit logLinesChanged();
    });
}

int MainWindow::keyToChannel(int key) const
{
    switch (key) {
    case Qt::Key_1: return 1;
    case Qt::Key_2: return 2;
    case Qt::Key_3: return 3;
    case Qt::Key_4: return 4;
    case Qt::Key_5: return 5;
    case Qt::Key_6: return 6;
    case Qt::Key_7: return 7;
    case Qt::Key_8: return 8;
    case Qt::Key_9: return 9;
    case Qt::Key_0: return 10;
    case Qt::Key_Q: return 11;
    case Qt::Key_W: return 12;
    case Qt::Key_E: return 13;
    case Qt::Key_R: return 14;
    case Qt::Key_T: return 15;
    case Qt::Key_Y: return 16;
    case Qt::Key_U: return 17;
    case Qt::Key_I: return 18;
    case Qt::Key_O: return 19;
    case Qt::Key_P: return 20;
    case Qt::Key_A: return 21;
    case Qt::Key_S: return 22;
    case Qt::Key_D: return 23;
    case Qt::Key_F: return 24;
    case Qt::Key_G: return 25;
    case Qt::Key_H: return 26;
    case Qt::Key_J: return 27;
    case Qt::Key_K: return 28;
    case Qt::Key_L: return 29;
    case Qt::Key_Z: return 30;
    case Qt::Key_X: return 31;
    case Qt::Key_C: return 32;
    default: return 0;
    }
}

QString MainWindow::setChannelCount(int count)
{
    if (count < 1 || count > KeyMapping::kMaxChannelCount) {
        return QStringLiteral("键位数须在 1 到 32 之间。");
    }
    const int oldCount = m_mapping.channelCount();
    if (count == oldCount) {
        return QString();
    }
    if (count < oldCount) {
        for (int channel = oldCount; channel > count; --channel) {
            const int note = m_mapping.midiNoteForChannel(channel);
            if (note >= 0) {
                m_recorder.note(note, false, 0);
            }
            m_aggregator->setChannel(channel, false);
        }
        m_aggregator->flushNow();
    } else {
        m_aggregator->setChannelLimit(count);
    }
    if (!m_mapping.setChannelCount(count)) {
        return QStringLiteral("没有足够的空闲 MIDI 音高。");
    }
    m_aggregator->setChannelLimit(count);
    notifyMappingChanged();
    emit channelCountChanged();
    clearActiveChannels();
    appendLog(QStringLiteral("键位数已设为 %1。").arg(count));
    saveSettings();
    return QString();
}

void MainWindow::setRecordWindowMs(int ms)
{
    m_recorder.setWindowMs(ms);
    emit recordingChanged();
    saveSettings();
}

void MainWindow::setRecordDebounceMs(int ms)
{
    m_recorder.setDebounceMs(ms);
    emit recordingChanged();
    saveSettings();
}

QString MainWindow::startRecording()
{
    if (m_recorder.isRecording()) {
        return QStringLiteral("已经在录制。");
    }
    m_recorder.start();
    emit recordingChanged();
    appendLog(QStringLiteral("开始录制：聚合窗 %1 ms，消抖 %2 ms。")
                  .arg(m_recorder.windowMs())
                  .arg(m_recorder.debounceMs()));
    return QStringLiteral("正在录制。短窗内的按键会写成同一时刻。");
}

QString MainWindow::stopRecordingAndSave(const QUrl &url)
{
    if (!m_recorder.isRecording()) {
        return QStringLiteral("当前没有在录制。");
    }
    QString path = localPathFromUrl(url);
    if (path.isEmpty()) {
        return QStringLiteral("保存路径无效，录制仍在继续。");
    }
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".mid");
    }
    QString error;
    if (!m_recorder.saveSmf(path, error)) {
        appendLog(error);
        return error;
    }
    m_recorder.clear();
    emit recordingChanged();
    appendLog(QStringLiteral("录制已保存：%1").arg(path));
    return QStringLiteral("已保存 %1").arg(QFileInfo(path).fileName());
}

void MainWindow::attachKeyHandler(QObject *window)
{
    if (!window || m_keyTarget == window) {
        return;
    }
    if (m_keyTarget) {
        m_keyTarget->removeEventFilter(this);
    }
    m_keyTarget = window;
    m_keyTarget->installEventFilter(this);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_keyTarget) {
        if (event->type() == QEvent::WindowDeactivate) {
            // 窗口失去焦点时收不到 KeyRelease，主动补发 OFF，避免“卡键”。
            releaseHeldKeys();
        } else if (m_activeMode == 2) {
            if (event->type() == QEvent::KeyPress) {
                if (handleDirectKeyPress(static_cast<QKeyEvent *>(event))) {
                    return true;
                }
            } else if (event->type() == QEvent::KeyRelease) {
                if (handleDirectKeyRelease(static_cast<QKeyEvent *>(event))) {
                    return true;
                }
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

bool MainWindow::handleDirectKeyPress(QKeyEvent *event)
{
    if (m_activeMode != 2 || event->isAutoRepeat()) {
        return false;
    }
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
        return false;
    }
    const int ch = keyToChannel(event->key());
    if (ch < 1 || ch > m_mapping.channelCount()) {
        return false;
    }
    if (m_keyHeld[ch - 1]) {
        return true;
    }
    m_keyHeld[ch - 1] = true;
    onDirectPressed(ch);
    return true;
}

bool MainWindow::handleDirectKeyRelease(QKeyEvent *event)
{
    if (m_activeMode != 2 || event->isAutoRepeat()) {
        return false;
    }
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
        return false;
    }
    const int ch = keyToChannel(event->key());
    if (ch < 1 || ch > m_mapping.channelCount()) {
        return false;
    }
    if (m_keyHeld[ch - 1]) {
        m_keyHeld[ch - 1] = false;
        onDirectReleased(ch);
    }
    return true;
}

void MainWindow::releaseHeldKeys()
{
    for (int i = 0; i < m_keyHeld.size(); ++i) {
        if (!m_keyHeld.at(i)) {
            continue;
        }
        m_keyHeld[i] = false;
        onDirectReleased(i + 1);
    }
}

QString MainWindow::localPathFromUrl(const QUrl &url)
{
    if (url.isLocalFile()) {
        return QDir::toNativeSeparators(url.toLocalFile());
    }
    const QString text = url.toString();
    if (text.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        return QDir::toNativeSeparators(QUrl(text).toLocalFile());
    }
    return QDir::toNativeSeparators(text);
}

QString MainWindow::formatMs(qint64 ms)
{
    if (ms < 0) {
        ms = 0;
    }
    const qint64 totalSec = ms / 1000;
    return QStringLiteral("%1:%2.%3")
        .arg(totalSec / 60, 2, 10, QLatin1Char('0'))
        .arg(totalSec % 60, 2, 10, QLatin1Char('0'))
        .arg(ms % 1000, 3, 10, QLatin1Char('0'));
}
