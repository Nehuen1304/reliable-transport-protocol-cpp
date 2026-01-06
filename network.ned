simple Generator
{
    parameters:
        volatile double generationInterval @unit(s); // sec
        volatile int packetByteSize = default(12500); // Bytes, 100kbits
        @display("i=block/source");
    gates:
        output out;
}

simple Queue
{
    parameters:
        volatile double serviceTime @unit(s); // sec
        volatile int bufferSize = default(200); // Paquetes (suficientemente grande)
        @display("i=block/queue;q=buffer");
    gates:
        input in;
        output out;
}

simple Sink
{
    parameters:
        @display("i=block/sink");
    gates:
        input in;
}

simple TransportTx
{
    parameters:
        int txBufferSize = default(2000000);      // en paquetes
        double initialCwnd = default(1);        // en segmentos/paquetes
        int packetByteSize = default(12500);   // B, para DataPacket (debe coincidir con Generator)
        int initialAdvertisedWindow = default(20); // en segmentos/paquetes
        @display("i=block/layer");
    gates:
        input fromApp; // Paquetes desde Generator
        inout toOut;   // Conexión bidireccional a la red (datos out, feedback in)
}

simple TransportRx
{
    parameters:
        int rxBufferSize = default(200);          // en paquetes/segmentos
        // caso 1
        double appProcessingDelay @unit(s) = default(0.2s); // s, tiempo para 'procesar' y enviar al Sink
        
        //caso 2
        // double appProcessingDelay @unit(s) = default(0.1s); // s, tiempo para 'procesar' y enviar al Sink
        
        @display("i=block/layer");
    gates:
        output toApp; // Paquetes hacia Sink
        inout toOut;  // Conexión bidireccional a la red (datos in, feedback out)
}

// Nodo Transmisor: Contiene Generador y TransportTx
module NodeTx
{
    parameters:
        double nodeTxGenIntervalParam @unit(s); // Parámetro para recibir el generationInterval
        @display("i=block/compound");
    gates:
        output dataOut;     // Salida de paquetes de datos
        input feedbackIn;   // Entrada de paquetes de feedback
    submodules:
        gen: Generator {
            parameters:
                generationInterval = parent.nodeTxGenIntervalParam; // Asignar desde el parámetro de NodeTx
                @display("p=50,50");
        }
        transport: TransportTx {
            parameters:
                // packetByteSize usará el default (12500), igual que gen
                @display("p=50,120");
        }
    connections:
        gen.out --> transport.fromApp;
        transport.toOut$o --> dataOut;  // Salida de datos de TransportTx
        feedbackIn --> transport.toOut$i; // Entrada de feedback a TransportTx
}

// Nodo Receptor: Contiene TransportRx y Sink
module NodeRx
{
    parameters:
        @display("i=block/compound");
    gates:
        input dataIn;       // Entrada de paquetes de datos
        output feedbackOut;  // Salida de paquetes de feedback
    submodules:
        transport: TransportRx {
            parameters:
                @display("p=50,50");
        }
        sink: Sink {
            parameters:
                @display("p=50,120");
        }
    connections:
        dataIn --> transport.toOut$i;    // Entrada de datos a TransportRx

        //caso 1
        transport.toApp --> { datarate = 0.5Mbps; } --> sink.in;

        //caso2
        // transport.toApp --> { datarate = 1Mbps; } --> sink.in;
        
        transport.toOut$o --> feedbackOut; // Salida de feedback de TransportRx
}

// Definición de la red principal del laboratorio 3
network Network
{
    parameters:
        // Intervalo de generación de paquetes de la aplicación (Generator)
        // Modificar 'default' para cambiar el valor base para las simulaciones.
        // O anular en omnetpp.ini: Network.networkGenerationInterval = exponential(0.05s) // Nombre actualizado
        // double networkGenerationInterval @unit(s) = default(0.1s); // Renombrado de generationInterval

        // Parámetros para el Caso de Estudio 1 (predeterminados)
        // Para Caso de Estudio 2, modificar los valores 'default' aquí:
        // q0ServiceTime = exponential(0.0008s)
        // q0DataRate = 0.5Mbps
        double q0ServiceTime @unit(s);         // Tiempo de servicio de queue0
        double q1ServiceTime @unit(s) = default(0s);

        //caso 1
        double q0DataRate @unit(Mbps) = default(1Mbps);       // Data rate del enlace de datos principal

        //caso 2
        // double q0DataRate @unit(Mbps) = default(0.5Mbps);       // Data rate del enlace de datos principal

        @display("bgl=10,10,grey95"); // Fondo y tamaño
    submodules:
        nodeTx: NodeTx {
            parameters:
                // nodeTxGenIntervalParam = parent.networkGenerationInterval; // Corregido: Usar parent para referirse al parámetro de Network
                @display("p=100,150;is=s"); // Posición e icono
        }
        queue0: Queue { // Cola para paquetes de datos (NodeTx -> NodeRx)
            parameters:
                serviceTime = q0ServiceTime; // Asignar desde el parámetro de red
                // bufferSize usará el default de simple Queue (100000)
                @display("p=250,100;q=queue"); // Posición e icono de cola
        }
        nodeRx: NodeRx {
            parameters:
                @display("p=400,150;is=s"); // Posición e icono
        }
        queue1: Queue { // Cola para paquetes de feedback (NodeRx -> NodeTx)
            parameters:
                bufferSize = default(2000000);
                serviceTime = q1ServiceTime;
                // serviceTime y bufferSize usarán los defaults de simple Queue (0s, 100000)
                @display("p=250,200;q=queue"); // Posición e icono de cola
        }
    connections:
        // Ruta de datos
        nodeTx.dataOut --> { datarate = parent.q0DataRate; delay = 0.0001s; } --> queue0.in; // 100us = 0.0001s
        queue0.out -->   { datarate = parent.q0DataRate; delay = 0.0001s; } --> nodeRx.dataIn;

        // Ruta de feedback (sin tardanza)
        nodeRx.feedbackOut --> queue1.in;
        queue1.out --> nodeTx.feedbackIn;
}