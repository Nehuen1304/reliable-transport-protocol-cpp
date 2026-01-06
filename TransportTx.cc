#include <omnetpp.h>
#include "Packet.h" // Asumiendo que Packet.h genera Packet_m.h con makefiles de OMNeT++

using namespace omnetpp;

class TransportTx : public cSimpleModule {
  private:
    // Parameters
    int txBufferSizeParam; // Max packets in buffer
    double initialCwndParam; // Initial congestion window size (in segments/packets)
    int packetByteSizeParam; // Size of data packets in bytes
    int initialAdvertisedWindowParam; // Initial guess for Rx window

    // State variables
    cQueue txBuffer; // Buffer for packets from the application
    double cwnd; // Congestion window (packets)
    double advertisedWindowRx; // Advertised window from Rx (packets)
    long lastAckReceived;
    int duplicateAckCount;
    long nextSequenceNumberToSend;
    // ssthresh is typically used with AIMD, but the summary described a "simplified AIMD"
    // double ssthresh;

    cMessage *sendTimer; // Timer to trigger sending packets

    // NUEVOS Vectores para estadísticas
    cOutVector bufferSizeVector;       // Para el tamaño del buffer de Tx
    cOutVector packetDropVectorTx;     // Paquetes descartados por TransportTx (si su buffer se llena)
    cOutVector sendingDelayVector;     // Para el retardo de envío desde el buffer de Tx

    // Vectores/Señales para otros análisis (si se mantienen)
    cOutVector cwndVector;
    cOutVector effectiveWindowVector;
    cOutVector advertisedWindowRxVector;
    cOutVector duplicateAcksCountVector; // Para contar eventos de ACK duplicados
    cOutVector packetsSentIdVector;     // Para registrar IDs de paquetes enviados


  public:
    TransportTx() {}

  protected:
    virtual void initialize() override {
        // Get parameters
        txBufferSizeParam = par("txBufferSize");
        initialCwndParam = par("initialCwnd");
        packetByteSizeParam = par("packetByteSize");
        initialAdvertisedWindowParam = par("initialAdvertisedWindow");

        // Initialize state variables
        txBuffer.setName("txBuffer");
        cwnd = initialCwndParam;
        advertisedWindowRx = initialAdvertisedWindowParam; // Initial assumption
        lastAckReceived = -1; // No ACKs received yet
        duplicateAckCount = 0;
        nextSequenceNumberToSend = 0;
        // ssthresh = initialAdvertisedWindowParam; // A common choice for initial ssthresh

        sendTimer = new cMessage("sendTimer"); // Initialize the timer

        // Initialize cOutVectors for statistics
        bufferSizeVector.setName("Tx Buffer Size (Packets)");
        packetDropVectorTx.setName("Tx Packets Dropped (Buffer Full)");
        sendingDelayVector.setName("Tx Sending Delay (s)");

        cwndVector.setName("Congestion Window (Packets)");
        effectiveWindowVector.setName("Effective Window (Packets)");
        advertisedWindowRxVector.setName("Advertised Window Rx (Packets)");
        duplicateAcksCountVector.setName("Duplicate ACKs Received Count");
        packetsSentIdVector.setName("Sent Packet ID Tx");


        // Record initial values
        bufferSizeVector.record(txBuffer.getLength());
        cwndVector.record(cwnd);
        advertisedWindowRxVector.record(advertisedWindowRx);
        effectiveWindowVector.record(std::min(cwnd, advertisedWindowRx));
    }

    virtual void handleMessage(cMessage *msg) override {
        if (msg == sendTimer) {
            EV << "sendTimer triggered.\\n";
            trySendPacket();
        } else if (msg->getArrivalGateId() == gate("fromApp")->getId()) { // Message from Application (Generator)
            if (txBuffer.getLength() >= txBufferSizeParam) {
                EV << "Tx Buffer full, dropping packet from App\\n";
                packetDropVectorTx.record(1); // Record drop event
                delete msg;
                return;
            }
            // Enqueue the packet from the application
            msg->setTimestamp(); // Set timestamp for calculating sending delay later
            txBuffer.insert(msg);
            bufferSizeVector.record(txBuffer.getLength()); // Record buffer size change
            EV << "Packet from App enqueued. Buffer length: " << txBuffer.getLength() << "\\n";
            trySendPacket();

        } else if (msg->getArrivalGateId() == gate("toOut$i")->getId()) { // Message from Network (FeedbackPacket from TransportRx)
            FeedbackPacket *fbPkt = check_and_cast<FeedbackPacket *>(msg);
            EV << "FeedbackPacket received. ACK: " << fbPkt->getAckNumber()
               << ", AdvWinRx: " << fbPkt->getRemainingBufferSpaceRx() << "\\n";

            advertisedWindowRx = fbPkt->getRemainingBufferSpaceRx();
            advertisedWindowRxVector.record(advertisedWindowRx);

            long ackNum = fbPkt->getAckNumber();

            if (ackNum > lastAckReceived) { // New ACK
                cwnd += 1.0;
                lastAckReceived = ackNum;
                duplicateAckCount = 0;
                EV << "New ACK received. cwnd increased to: " << cwnd << "\\n";
            } else if (ackNum == lastAckReceived) { // Duplicate ACK
                duplicateAckCount++;
                duplicateAcksCountVector.record(duplicateAckCount); // Record duplicate ACK event
                EV << "Duplicate ACK " << ackNum << " received. Count: " << duplicateAckCount << "\\n";
                if (duplicateAckCount == 3) {
                    cwnd = std::max(1.0, cwnd / 2.0);
                    EV << "3 Duplicate ACKs. cwnd halved to: " << cwnd << "\\n";
                    duplicateAckCount = 0; // Reset after reacting
                }
            }
            delete fbPkt;
            trySendPacket();

        } else {
            EV << "Unknown message type received.\\n";
            delete msg;
        }
        cwndVector.record(cwnd);
        effectiveWindowVector.record(std::min(cwnd, advertisedWindowRx));
    }

    void trySendPacket() {
        cGate* gateOut = gate("toOut$o");

        while (!txBuffer.isEmpty() &&
               (nextSequenceNumberToSend - (lastAckReceived + 1)) < std::min(cwnd, advertisedWindowRx))
        {
            if (gateOut->getTransmissionChannel()->isBusy()) {
                if (sendTimer->isScheduled()) {
                    cancelEvent(sendTimer);
                }
                simtime_t finishTime = gateOut->getTransmissionChannel()->getTransmissionFinishTime();
                EV << "Gate busy. Scheduling sendTimer for t=" << finishTime << " to retry send.\\n";
                scheduleAt(finishTime, sendTimer);
                return;
            }

            cPacket *appPkt = (cPacket *)txBuffer.pop();
            bufferSizeVector.record(txBuffer.getLength()); // Record buffer size change

            // Calculate and record sending delay
            simtime_t delay = simTime() - appPkt->getTimestamp();
            sendingDelayVector.record(delay);

            DataPacket *dataPkt = new DataPacket("DataPacket");
            dataPkt->setSequenceNumber(nextSequenceNumberToSend);
            dataPkt->setByteLength(packetByteSizeParam);

            EV << "Sending DataPacket seq: " << nextSequenceNumberToSend
               << ", size: " << packetByteSizeParam << "B. Delay in Tx buffer: " << delay << "s. Gate was free.\\n";
            send(dataPkt, gateOut);
            packetsSentIdVector.record(nextSequenceNumberToSend);


            nextSequenceNumberToSend++;
            delete appPkt; // Delete the original message from App

            if (!txBuffer.isEmpty() &&
                (nextSequenceNumberToSend - (lastAckReceived + 1)) < std::min(cwnd, advertisedWindowRx))
            {
                if (sendTimer->isScheduled()) {
                    cancelEvent(sendTimer);
                }
                simtime_t finishTime = gateOut->getTransmissionChannel()->getTransmissionFinishTime();
                EV << "Packet seq=" << (nextSequenceNumberToSend - 1) << " sent. Scheduling sendTimer for t=" << finishTime << " for next packet.\\n";
                scheduleAt(finishTime, sendTimer);
                return;
            }
        }

        EV << "trySendPacket finished check. Outstanding: " << (nextSequenceNumberToSend - (lastAckReceived + 1))
           << ", EffWin: " << std::min(cwnd, advertisedWindowRx)
           << ", Buffer: " << txBuffer.getLength() << "\\n";
        effectiveWindowVector.record(std::min(cwnd, advertisedWindowRx)); // ensure this is up-to-date
    }

    virtual void finish() override {
        EV << "TransportTx Finish:\\n";
        EV << "  Final cwnd: " << cwnd << "\\n";
        EV << "  Final advertisedWindowRx: " << advertisedWindowRx << "\\n";
        EV << "  Total packets sent (nextSequenceNumberToSend): " << nextSequenceNumberToSend << "\\n";
        EV << "  Packets remaining in txBuffer: " << txBuffer.getLength() << "\\n";

        if (sendTimer && sendTimer->isScheduled()) { // Check if sendTimer is not null
            cancelAndDelete(sendTimer);
        } else if (sendTimer) {
            delete sendTimer;
        }
        sendTimer = nullptr; // Avoid dangling pointer

        // Clear buffer if any packets are left
        while(!txBuffer.isEmpty()) {
            delete txBuffer.pop();
        }
    }
};

Define_Module(TransportTx);