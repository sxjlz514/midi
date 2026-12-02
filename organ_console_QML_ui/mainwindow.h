/**
 * @file mainwindow.h
 * @brief 纯 QObject 后端：串口/MIDI/映射/回放/录制/OCF 转换，供 QML 调用。
 *
 * 本类不再创建任何 QWidget 界面。文件选择、保存和错误提示由 QML
 * (QtQuick.Dialogs) 负责；这里只接收 QUrl / 路径并返回结果字符串。
 */

#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "keymapping.h"
#include "keystateaggregator.h"
#include "midiinput.h"
#include "midiparser.h"
#include "midirecorder.h"
#include "midiplayer.h"
#include "ocffile.h"
#include "serialclient.h"

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

class QProcess;
class QKeyEvent;
class QEvent;

class MainWindow : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool serialConnected READ serialConnected NOTIFY serialStateChanged)
    Q_PROPERTY(QString serialStatus READ serialStatus NOTIFY serialStateChanged)
    Q_PROPERTY(QString linkedPort READ linkedPort NOTIFY serialStateChanged)
    Q_PROPERTY(int baudRate READ baudRate NOTIFY serialStateChanged)
    Q_PROPERTY(bool remoteDebug READ remoteDebug WRITE setRemoteDebug NOTIFY remoteDebugChanged)
    Q_PROPERTY(QStringList midiInputDevices READ midiInputDevices NOTIFY midiInputStateChanged)
    Q_PROPERTY(bool midiInputOpen READ midiInputOpen NOTIFY midiInputStateChanged)
    Q_PROPERTY(QString currentFile READ currentFile NOTIFY fileStateChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY playbackPositionChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY fileStateChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playbackStateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY playbackStateChanged)
    Q_PROPERTY(int tempoPercent READ tempoPercent NOTIFY playbackStateChanged)
    Q_PROPERTY(QStringList logLines READ logLines NOTIFY logLinesChanged)
    Q_PROPERTY(QVariantList mappingRows READ mappingRows NOTIFY mappingRowsChanged)
    Q_PROPERTY(int mappingStartNote READ mappingStartNote NOTIFY mappingRowsChanged)
    Q_PROPERTY(int mappingEndNote READ mappingEndNote NOTIFY mappingRowsChanged)
    Q_PROPERTY(int channelCount READ channelCount NOTIFY channelCountChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(int recordWindowMs READ recordWindowMs NOTIFY recordingChanged)
    Q_PROPERTY(int recordDebounceMs READ recordDebounceMs NOTIFY recordingChanged)
    Q_PROPERTY(bool converting READ converting NOTIFY conversionStateChanged)
    Q_PROPERTY(QString lastOcfPath READ lastOcfPath NOTIFY conversionStateChanged)
    Q_PROPERTY(QVariantList waterfallNotes READ waterfallNotes NOTIFY waterfallNotesChanged)
    Q_PROPERTY(bool virtualPlayback READ virtualPlayback WRITE setVirtualPlayback NOTIFY virtualPlaybackChanged)
    Q_PROPERTY(quint32 activeChannels READ activeChannels NOTIFY activeChannelsChanged)
    Q_PROPERTY(QVariantMap lastMidiEvent READ lastMidiEvent NOTIFY lastMidiEventChanged)

public:
    explicit MainWindow(QObject *parent = nullptr);
    ~MainWindow() override;

    bool serialConnected() const;
    QString serialStatus() const;
    QString linkedPort() const { return m_linkPort; }
    int baudRate() const { return m_baudRate; }
    bool remoteDebug() const { return m_debugEnabled; }
    QStringList midiInputDevices() const { return m_midiDevices; }
    bool midiInputOpen() const;
    QString currentFile() const { return m_currentFile; }
    qint64 positionMs() const { return m_positionMs; }
    qint64 durationMs() const { return m_durationMs; }
    bool playing() const;
    bool paused() const;
    int tempoPercent() const { return m_tempoPercent; }
    QStringList logLines() const { return m_logs; }
    QVariantList mappingRows() const;
    int mappingStartNote() const { return m_mapping.midiNoteForChannel(1); }
    int mappingEndNote() const { return m_mapping.midiNoteForChannel(m_mapping.channelCount()); }
    int channelCount() const { return m_mapping.channelCount(); }
    bool recording() const { return m_recorder.isRecording(); }
    int recordWindowMs() const { return m_recorder.windowMs(); }
    int recordDebounceMs() const { return m_recorder.debounceMs(); }
    bool converting() const { return m_converterProcess != nullptr; }
    QString lastOcfPath() const { return m_lastOcfPath; }
    QVariantList waterfallNotes() const { return m_waterfallNotes; }
    bool virtualPlayback() const { return m_virtualPlayback; }
    /** 当前点亮的通道位图，bit0=通道1。 */
    quint32 activeChannels() const { return m_activeChannels; }
    /** 最近一次外部 MIDI 输入：note/name/velocity/on/channel。 */
    QVariantMap lastMidiEvent() const { return m_lastMidiEvent; }

    /** 瀑布流用：播放中返回播放器实时位置，避免仅依赖节拍通知。 */
    Q_INVOKABLE qint64 livePositionMs() const;

    Q_INVOKABLE void setVirtualPlayback(bool enabled);
    Q_INVOKABLE void setRemoteDebug(bool enabled);
    Q_INVOKABLE void clearAll();

    Q_INVOKABLE void refreshSerialPorts();
    Q_INVOKABLE void setBaudRate(int baudRate);
    Q_INVOKABLE void refreshMidiInputs();
    Q_INVOKABLE void toggleMidiInput(int deviceIndex);

    /** 把 QML 顶层窗口的键盘事件接到直接控制页。 */
    void attachKeyHandler(QObject *window);

    /** QML FileDialog 选中的本地文件。 */
    Q_INVOKABLE bool loadControlFile(const QUrl &url);
    /** QML FileDialog 选中的 MIDI；结果通过 conversionFinished 返回。 */
    Q_INVOKABLE void convertMidiToOcf(const QUrl &inputUrl, const QString &mappingMode,
                                      int rangeStart, int rangeEnd, int windowMs);
    /** 读取当前/指定 OCF 的文本解析。 */
    Q_INVOKABLE QString readOcfText(const QString &path);
    Q_INVOKABLE QString readOcfFile(const QUrl &url);

    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void setTempo(int percent);
    Q_INVOKABLE void pressChannel(int channel);
    Q_INVOKABLE void releaseChannel(int channel);
    Q_INVOKABLE void allOff();
    Q_INVOKABLE QString setMappingNote(int channel, int midiNote);
    Q_INVOKABLE void resetMapping();
    Q_INVOKABLE void activateMode(int modeIndex);
    /** 将键位数改为 1..32。失败时返回原因，成功返回空字符串。 */
    Q_INVOKABLE QString setChannelCount(int count);
    Q_INVOKABLE void setRecordWindowMs(int ms);
    Q_INVOKABLE void setRecordDebounceMs(int ms);

    /** 开始录制；返回给界面提示的一句话。 */
    Q_INVOKABLE QString startRecording();
    /** 停止录制并保存到 QML 选择的文件；取消保存时继续录制。 */
    Q_INVOKABLE QString stopRecordingAndSave(const QUrl &url);

signals:
    void serialStateChanged();
    void remoteDebugChanged();
    void midiInputStateChanged();
    void fileStateChanged();
    void playbackStateChanged();
    void playbackPositionChanged();
    void logLinesChanged();
    void mappingRowsChanged();
    void channelCountChanged();
    void recordingChanged();
    void conversionStateChanged();
    void conversionFinished(bool success, const QString &path, const QString &error);
    void waterfallNotesChanged();
    void virtualPlaybackChanged();
    void activeChannelsChanged();
    void lastMidiEventChanged();

protected:
    /** QML 顶层窗口：直接控制页的按键与失焦释放。 */
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void scanForBoard();
    void onProbeFinished(const QString &portName, bool matched);
    void onSerialBytes(const QString &text);
    void onSerialError(const QString &text);
    void onSerialConnectionChanged(bool connected);
    void onModeTabChanged(int index);

    void refreshMidiDevices();
    void onLiveNoteOn(int midiNote, int velocity);
    void onLiveNoteOff(int midiNote, int velocity);

    void onChannelCommand(int channel, bool on);
    void onBitmapCommand(quint32 bitmap);
    void onUnmappedNote(int midiNote, bool on);
    void onPlayerFinished();
    void onPositionChanged(qint64 ms);

    void onDirectPressed(int channel);
    void onDirectReleased(int channel);
    void onAllOffClicked();
    void onResetMapping();
    /** 聚合器发出 ST 快照时写日志（仅调试开）。 */
    void onSnapshotSent(quint32 bitmap, quint16 seq);
    void onFrameAcked(quint16 seq);
    void onFrameRejected(quint16 seq, int code);
    void onFrameRetry(quint16 seq, int attempt);
    void onTransmissionFailed(quint16 seq, quint32 bitmap);

private:
    void rebuildWaterfallNotes();
    bool loadControlFilePath(const QString &path);
    void notifyMappingChanged();
    QString settingsFilePath(bool forWrite) const;
    void loadSettings();
    void saveSettings() const;
    void startOcfConversion(const QString &inputPath, const QString &mappingMode,
                            int rangeStart, int rangeEnd, int windowMs);
    void appendLog(const QString &text);
    int keyToChannel(int key) const;
    bool handleDirectKeyPress(QKeyEvent *event);
    bool handleDirectKeyRelease(QKeyEvent *event);
    /** 松开所有仍按住的直接控制键。 */
    void releaseHeldKeys();
    bool sendChannel(int channel, bool on);
    void highlightChannel(int channel, bool on);
    void clearActiveChannels();
    void updateLastMidiEvent(int midiNote, int velocity, bool on);
    static QString localPathFromUrl(const QUrl &url);
    static QString formatMs(qint64 ms);

    SerialClient *m_serial = nullptr;           /**< 主板 COM */
    KeyStateAggregator *m_aggregator = nullptr; /**< 短窗位图聚合 */
    MidiInputDevice *m_midiIn = nullptr;        /**< 外接 MIDI */
    MidiPlayer *m_player = nullptr;             /**< 文件回放 */
    KeyMapping m_mapping;                       /**< 音高↔通道 */
    PerformanceRecorder m_recorder;             /**< 演奏录制 */

    QStringList m_midiDevices; /**< 缓存的 MIDI 输入设备名 */
    QVector<bool> m_keyHeld;   /**< 键盘按住防连发 */

    bool m_loadingSettings = false; /**< 加载 setting.txt 时禁止回写 */
    bool m_debugEnabled = false;    /**< 调试回报开关 */
    bool m_virtualPlayback = false; /**< 虚拟演奏：不连串口也可播瀑布流 */
    bool m_probeBusy = false;
    qint64 m_durationMs = 0;
    qint64 m_positionMs = 0;
    int m_tempoPercent = 100;
    int m_activeMode = -1;
    int m_baudRate = 115200;
    quint32 m_activeChannels = 0; /**< 当前点亮通道位图 */
    QStringList m_logs;
    QString m_currentFile;
    QString m_lastOcfPath;
    QString m_linkPort;
    QStringList m_probeQueue;
    QVariantList m_waterfallNotes;
    QVariantMap m_lastMidiEvent;
    QVector<MidiNoteEvent> m_controlEvents;
    QVector<OcfFrame> m_controlFrames;
    bool m_controlIsOcf = false;
    QProcess *m_converterProcess = nullptr;
    bool m_logNotifyPending = false;
    QTimer m_scanTimer;
    QObject *m_keyTarget = nullptr; /**< QML 顶层窗口（不拥有） */
};

#endif // MAINWINDOW_H
