#include <omnetpp.h>
#include "Packet.h" // Asumiendo que Packet.h genera Packet_m.h

using namespace omnetpp;

class TransportRx : public cSimpleModule {
  private:
    // Parameters
    int rxBufferSizeParam; // Max packets in Rx buffer (in packets)
    double appProcessingDelayParam; // Time to process a packet before sending to Sink

    // State variables
    cQueue rxBuffer; // Buffer for incoming data packets
    long expectedSequenceNumber;
    long ackToSend; // Stores the ACK number for the last correctly received in-order packet
    cMessage *sendToAppTimer;

    // NUEVOS Vectores para estadísticas
    cOutVector bufferToAppSizeVector;   // Para el tamaño del buffer de Rx (que va hacia la App)
    cOutVector packetDropVectorRx;      // Paquetes descartados por TransportRx por buffer lleno
    cOutVector receivedPacketIdVector;  // Para registrar IDs de paquetes recibidos correctamente
    cOutVector feedbackSentAckVector;   // Para contar los feedbacks enviados (registrando el ACK)

    // Vectores/Señales para otros análisis (si se mantienen)
    cOutVector packetsToAppIdVector;     // Para registrar IDs de paquetes enviados a la App/Sink
    cOutVector remainingBufferSpaceVector;


  public:
    TransportRx() : sendToAppTimer(nullptr) {}
    virtual ~TransportRx() {
        if (sendToAppTimer) { // Check before cancelAndDelete
             cancelAndDelete(sendToAppTimer);
             sendToAppTimer = nullptr;
        }
    }

  protected:
    virtual void initialize() override {
        rxBufferSizeParam = par("rxBufferSize");
        appProcessingDelayParam = par("appProcessingDelay"); // Example: 0.001s

        rxBuffer.setName("rxBuffer");
        expectedSequenceNumber = 0;
        ackToSend = -1; // No packets received yet, so no valid ACK to send initially

        sendToAppTimer = new cMessage("sendToAppTimer");

        // Initialize cOutVectors for statistics
        bufferToAppSizeVector.setName("Rx Buffer Size (Packets)");
        packetDropVectorRx.setName("Rx Packets Dropped (Buffer Full)");
        receivedPacketIdVector.setName("Rx Received Packet ID");
        feedbackSentAckVector.setName("Rx Feedback Sent (ACK Number)");

        packetsToAppIdVector.setName("Packets to App/Sink ID (Rx)");
        remainingBufferSpaceVector.setName("Rx Remaining Buffer Space (Packets)");


        // Record initial values
        bufferToAppSizeVector.record(rxBuffer.getLength());
        remainingBufferSpaceVector.record(rxBufferSizeParam - rxBuffer.getLength());
    }

    virtual void handleMessage(cMessage *msg) override {
        if (msg->isSelfMessage() && msg == sendToAppTimer) {
            handleEndServiceToAppTimer();
        } else if (msg->getArrivalGateId() == gate("toOut$i")->getId()) { // DataPacket from Network
            DataPacket *dataPkt = check_and_cast<DataPacket *>(msg);
            handleDataPacketFromNet(dataPkt);
        } else {
            EV << "Unknown message type received at TransportRx.\\n";
            delete msg;
        }
    }

    void handleDataPacketFromNet(DataPacket *dataPkt) {
        EV << "DataPacket received. Seq: " << dataPkt->getSequenceNumber()
           << ", Expected: " << expectedSequenceNumber << "\\n";
        // No se registra receivedPacketIdVector aquí todavía, solo si se acepta y encola.

        int currentRxBufferLength = rxBuffer.getLength();
        int remainingSpace = rxBufferSizeParam - currentRxBufferLength;

        if (dataPkt->getSequenceNumber() == expectedSequenceNumber) {
            if (remainingSpace > 0) {
                rxBuffer.insert(dataPkt); // Enqueue the packet
                bufferToAppSizeVector.record(rxBuffer.getLength()); // Record buffer size change
                receivedPacketIdVector.record(dataPkt->getSequenceNumber()); // Record ID of correctly received packet
                EV << "Packet seq " << dataPkt->getSequenceNumber() << " enqueued. RxBuffer length: " << rxBuffer.getLength() << "\\n";
                ackToSend = expectedSequenceNumber; // ACK for this packet
                expectedSequenceNumber++;

                if (!sendToAppTimer->isScheduled()) {
                    scheduleAt(simTime() + appProcessingDelayParam, sendToAppTimer);
                }
            } else {
                EV << "Rx Buffer full. Packet seq " << dataPkt->getSequenceNumber() << " discarded.\\n";
                packetDropVectorRx.record(dataPkt->getSequenceNumber()); // Record dropped packet ID
                delete dataPkt; // Discard packet
            }
        } else if (dataPkt->getSequenceNumber() < expectedSequenceNumber) {
            EV << "Duplicate/Old packet seq " << dataPkt->getSequenceNumber() << " received. Discarding.\\n";
            // No se considera un drop por buffer lleno, es un paquete ya procesado o antiguo
            delete dataPkt;
        } else { // Packet is out of order (seq > expectedSequenceNumber)
            EV << "Out-of-order packet seq " << dataPkt->getSequenceNumber() << " received. Discarding.\\n";
            // Tampoco es un drop por buffer lleno, es descarte por fuera de orden
            delete dataPkt;
        }

        sendFeedback(); // Se envía feedback independientemente de si el paquete fue aceptado, descartado o duplicado
                        // para informar el estado actual del receptor.
        remainingBufferSpaceVector.record(rxBufferSizeParam - rxBuffer.getLength());
    }

    void handleEndServiceToAppTimer() {
        if (!rxBuffer.isEmpty()) {
            DataPacket *dataPkt = check_and_cast<DataPacket *>(rxBuffer.pop());
            bufferToAppSizeVector.record(rxBuffer.getLength()); // Record buffer size change
            EV << "Sending packet seq " << dataPkt->getSequenceNumber() << " to App/Sink.\\n";
            send(dataPkt, "toApp"); // Send to Sink module
            packetsToAppIdVector.record(dataPkt->getSequenceNumber()); // Record ID of packet sent to App

            if (!rxBuffer.isEmpty()) {
                scheduleAt(simTime() + appProcessingDelayParam, sendToAppTimer);
            }
        }
        remainingBufferSpaceVector.record(rxBufferSizeParam - rxBuffer.getLength());
    }

    void sendFeedback() {
        FeedbackPacket *fbPkt = new FeedbackPacket("FeedbackPacket");
        fbPkt->setAckNumber(ackToSend);
        fbPkt->setRemainingBufferSpaceRx(rxBufferSizeParam - rxBuffer.getLength());
        fbPkt->setByteLength(20); // As per summary

        EV << "Sending FeedbackPacket. ACK: " << fbPkt->getAckNumber()
           << ", RemainingBufferSpaceRx: " << fbPkt->getRemainingBufferSpaceRx() << "\\n";
        send(fbPkt, "toOut$o"); // Send feedback to NodeTx
        feedbackSentAckVector.record(fbPkt->getAckNumber()); // Record ACK number of the sent feedback
    }

    virtual void finish() override {
        EV << "TransportRx Finish:\\n";
        EV << "  Expected next sequence number: " << expectedSequenceNumber << "\\n";
        EV << "  Packets remaining in rxBuffer: " << rxBuffer.getLength() << "\\n";
        // Clear buffer if any packets are left
        while(!rxBuffer.isEmpty()) {
            delete rxBuffer.pop();
        }
        // sendToAppTimer is handled by the destructor
    }
};

Define_Module(TransportRx);