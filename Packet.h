\
#ifndef PACKET_H_
#define PACKET_H_

#include <omnetpp.h>

class DataPacket : public omnetpp::cPacket {
  private:
    int sequenceNumber;

  public:
    // Constructor
    DataPacket(const char *name = "DataPacket", short kind = 0) : omnetpp::cPacket(name, kind) {}

    // Getters and setters
    int getSequenceNumber() const { return sequenceNumber; }
    void setSequenceNumber(int seqNum) { sequenceNumber = seqNum; }
};

class FeedbackPacket : public omnetpp::cPacket {
  private:
    long ackNumber;
    int remainingBufferSpaceRx;

  public:
    // Constructor
    FeedbackPacket(const char *name = "FeedbackPacket", short kind = 2) : omnetpp::cPacket(name, kind) {}

    // Getters and setters
    long getAckNumber() const { return ackNumber; }
    void setAckNumber(long ackNum) { ackNumber = ackNum; }

    int getRemainingBufferSpaceRx() const { return remainingBufferSpaceRx; }
    void setRemainingBufferSpaceRx(int bufferSpace) { remainingBufferSpaceRx = bufferSpace; }
};

#endif // PACKET_H_
