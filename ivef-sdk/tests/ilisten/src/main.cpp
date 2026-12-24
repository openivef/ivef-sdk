/*
 *  Tests how ilisten handles receive errors, by serving compressed streams to it.
 *
 *  usage: testilisten <path to ilisten>
 */

#include <iostream>

#include <QtCore>
#include <QtNetwork>

#include "ivefstreamhandler.h"

const int TIMEOUT_MS = 5000;
const char *const NO_ZLIB_CHILD = "--no-zlib-child";
const char *const INFLATE_ERROR = "Inflate error: ";

static int s_failures = 0;

static bool check(bool ok, const char *test, const char *what, const QByteArray &output) {
    if (ok)
        return true;
    ++s_failures;
    std::cout << "NOK " << test << ": " << what << "\n--- output\n"
              << output.constData() << "\n---" << std::endl;
    return false;
}

// A message that ilisten prints, recognisable by its reason.
static QByteArray message(const QByteArray &reason) {
    return "<MSG_IVEF><Header MsgRefId=\"6289936C-DFAC-11E0-B7BA-B2E24824019B\" Version=\"1.0\"/>"
           "<Body><LoginResponse Reason=\"" + reason + "\" "
           "ResponseOn=\"6289936C-DFAC-11E0-B7BA-B2E24824019B\" Result=\"1\"/></Body></MSG_IVEF>";
}

static QByteArray compressed(const QByteArray &data) {
    return qCompress(data).mid(4); // Qt prepends the size, zlib does not know about that
}

// A zlib stream that yields data and is then corrupt: block type 3 does not exist.
static QByteArray corruptAfter(const QByteArray &data) {
    QByteArray stream("\x78\x01", 2);
    if (!data.isEmpty()) {
        const int size = data.size();
        stream.append('\0'); // stored block, not the last one
        stream.append(char(size & 0xff)).append(char(size >> 8));
        stream.append(char(~size & 0xff)).append(char((~size >> 8) & 0xff));
        stream.append(data);
    }
    return stream.append('\x07');
}

// A running ilisten, connected to this test.
class Listener {
public:
    explicit Listener(const QString &program) {
        m_server.listen(QHostAddress::LocalHost);
        m_process.setProcessChannelMode(QProcess::MergedChannels);
        m_process.start(program, QStringList() << "--slipstream" << "--host=127.0.0.1"
                        << QString("--port=%1").arg(m_server.serverPort()));
        if (m_server.waitForNewConnection(TIMEOUT_MS))
            m_socket = m_server.nextPendingConnection();
    }
    ~Listener() {
        m_process.kill();
        m_process.waitForFinished();
    }
    void send(const QByteArray &data) {
        if (!m_socket)
            return;
        m_socket->write(data);
        while (m_socket->bytesToWrite() > 0 && m_socket->waitForBytesWritten(TIMEOUT_MS)) {}
    }
    bool waitForOutput(const QByteArray &text) {
        QElapsedTimer timer;
        timer.start();
        while (!m_output.contains(text) && timer.elapsed() < TIMEOUT_MS) {
            m_process.waitForReadyRead(100);
            m_output += m_process.readAll();
        }
        return m_output.contains(text);
    }
    // Close the connection and report whether ilisten ended normally because of it.
    bool endsAfterDisconnect() {
        if (m_socket)
            m_socket->disconnectFromHost();
        const bool finished = m_process.waitForFinished(TIMEOUT_MS);
        m_output += m_process.readAll();
        return finished && m_process.exitStatus() == QProcess::NormalExit
               && m_process.exitCode() == 0 && m_output.contains("iListen connection lost");
    }
    QByteArray output() const { return m_output; }

private:
    QTcpServer m_server;
    QTcpSocket *m_socket = nullptr; // owned by m_server
    QProcess m_process;
    QByteArray m_output;
};

// Send reads one by one, each after the inflate error of the previous one was reported.
// The message with reason "recovered" must be received, and ilisten must end on disconnect.
static void testRecovers(const QString &program, const char *test, const QList<QByteArray> &reads,
                         const QByteArray &alsoExpected = QByteArray()) {
    Listener listener(program);
    for (int i = 0; i < reads.size(); ++i) {
        if (i > 0 && !check(listener.waitForOutput(INFLATE_ERROR), test, "inflate error not reported", listener.output()))
            return;
        listener.send(reads.at(i));
    }
    if (check(listener.waitForOutput("recovered"), test, "valid message not received", listener.output())
        && check(listener.output().contains(INFLATE_ERROR), test, "inflate error not reported", listener.output())
        && check(listener.output().contains(alsoExpected), test, "earlier message not received", listener.output())
        && check(listener.endsAfterDisconnect(), test, "no normal exit after disconnect", listener.output()))
        std::cout << "OK  " << test << std::endl;
}

static void testEndsAfterCorruptStream(const QString &program) {
    const char *test = "disconnect after corrupt stream ends ilisten";
    Listener listener(program);
    listener.send(corruptAfter(""));
    if (check(listener.endsAfterDisconnect(), test, "no normal exit after disconnect", listener.output()))
        std::cout << "OK  " << test << std::endl;
}

static void testSlipstreamWithoutZlib() {
    const char *test = "slipstream without zlib exits with an error";
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(QCoreApplication::applicationFilePath(), QStringList() << NO_ZLIB_CHILD);
    const bool finished = process.waitForFinished(TIMEOUT_MS);
    if (!finished) {
        process.kill();
        process.waitForFinished();
    }
    const QByteArray output = process.readAll();
    if (check(finished, test, "process hangs", output)
        && check(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 1, test, "exit code is not 1", output)
        && check(output.count("Compression support is unavailable") == 1, test, "reason not printed exactly once", output))
        std::cout << "OK  " << test << std::endl;
}

static int runNoZlibChild(QCoreApplication &app) {
    ivef::Parser parser;
    IVEFStreamHandler handler(&parser);
    QTimer::singleShot(0, &handler, [&handler]() {
        handler.connectToServer("127.0.0.1", 1, "guest", "guest", "", true, false);
    });
    return app.exec();
}

int main(int argc, char *argv[]) {

    QCoreApplication app(argc, argv);
    if (argc != 2) {
        std::cerr << "syntax " << argv[0] << " <path to ilisten>" << std::endl;
        return 2;
    }
    if (app.arguments().at(1) == NO_ZLIB_CHILD)
        return runNoZlibChild(app);

    const QString program = app.arguments().at(1);
    const QByteArray valid = compressed(message("recovered"));
    typedef QList<QByteArray> Reads;

    testRecovers(program, "valid stream after corrupt stream in the same read",
                 Reads() << corruptAfter("") + valid);
    testRecovers(program, "valid stream in the read after a corrupt stream",
                 Reads() << corruptAfter("") << valid);
    testRecovers(program, "garbage between corrupt and valid stream",
                 Reads() << corruptAfter("") + "garbage" + valid);
    testRecovers(program, "garbage byte directly before valid stream",
                 Reads() << "A" + valid);
    testRecovers(program, "zlib header split between reads after corrupt stream",
                 Reads() << corruptAfter("") + valid.left(1) << valid.mid(1));
    testRecovers(program, "valid stream after stream with preset dictionary",
                 Reads() << QByteArray("\x78\xbb\x01\x02\x03\x04", 6) + valid);
    testRecovers(program, "complete message before the corruption is received",
                 Reads() << corruptAfter(message("earlier")) + valid, "earlier");
    testRecovers(program, "partial message before the corruption is discarded",
                 Reads() << corruptAfter(message("partial").left(100)) + valid);
    testRecovers(program, "partial UTF-8 character before the corruption is discarded",
                 Reads() << corruptAfter("\xc3") + valid);
    testEndsAfterCorruptStream(program);
    testSlipstreamWithoutZlib();

    std::cout << (s_failures ? "FAILED" : "all tests OK") << std::endl;
    return s_failures ? 1 : 0;
}
