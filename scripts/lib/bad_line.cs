// A bad internet connection between two copies of the game on one computer (scripts/coop_test.ps1): every packet of
// the guest and of the host goes through here, comes late, and now and then not at all. Loaded with Add-Type.
//
// The games don't know of it, so a run through it is judged as any other: net_fakelag and net_fakeloss would need
// sv_cheats, and Restart asks about both.
using System;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Threading;

public sealed class BadLine : IDisposable
{
    struct Packet
    {
        public byte[] Data;
        public long Due;
    }

    // Windows reports a port that nobody listens on as an error of the next receive, unless told not to.
    const int IgnoreClosedPorts = -1744830452;

    readonly Socket guestSide;
    readonly Socket hostSide;
    readonly EndPoint host;
    readonly int lag;
    readonly double loss;
    readonly BlockingCollection<Packet> toHost = new BlockingCollection<Packet>();
    readonly BlockingCollection<Packet> toGuest = new BlockingCollection<Packet>();
    volatile EndPoint guest;
    volatile bool over;

    // nothing gets through until then, in the stopwatch's ticks.
    long cutUntil;

    // the guest connects to port, and the host listens on hostPort. lag is what each way takes, in milliseconds, and
    // loss how many of a hundred packets are lost.
    public BadLine(int port, int hostPort, int lag, double loss)
    {
        this.lag = lag;
        this.loss = loss / 100.0;
        host = new IPEndPoint(IPAddress.Loopback, hostPort);

        guestSide = NewSocket(port);
        hostSide = NewSocket(0);

        Run(() => Receive(guestSide, toHost, 1));
        Run(() => Receive(hostSide, toGuest, 2));
        Run(() => Send(toHost, hostSide, () => host));
        Run(() => Send(toGuest, guestSide, () => guest));
    }

    // the line is dead for that long, as when a player's internet drops out.
    public void Cut(double seconds)
    {
        Interlocked.Exchange(ref cutUntil, Stopwatch.GetTimestamp() + (long)(seconds * Stopwatch.Frequency));
    }

    public void Dispose()
    {
        over = true;
        guestSide.Close();
        hostSide.Close();
        toHost.CompleteAdding();
        toGuest.CompleteAdding();
    }

    static Socket NewSocket(int port)
    {
        Socket socket = new Socket(AddressFamily.InterNetwork, SocketType.Dgram, ProtocolType.Udp);
        socket.Bind(new IPEndPoint(IPAddress.Loopback, port));

        if (Environment.OSVersion.Platform == PlatformID.Win32NT)
            socket.IOControl(IgnoreClosedPorts, new byte[4], null);

        return socket;
    }

    static void Run(ThreadStart work)
    {
        Thread thread = new Thread(work);
        thread.IsBackground = true;
        thread.Start();
    }

    // the same packets of a run are lost each time: a seed of its own for each way.
    void Receive(Socket socket, BlockingCollection<Packet> queue, int seed)
    {
        Random random = new Random(seed);
        byte[] buffer = new byte[65536];

        while (!over)
        {
            try
            {
                EndPoint from = new IPEndPoint(IPAddress.Any, 0);
                int size = socket.ReceiveFrom(buffer, ref from);

                // a guest that started again has another port.
                if (socket == guestSide)
                    guest = from;

                bool lost = random.NextDouble() < loss;
                bool cut = Stopwatch.GetTimestamp() < Interlocked.Read(ref cutUntil);

                if (lost || cut)
                    continue;

                Packet packet = new Packet();
                packet.Data = new byte[size];
                packet.Due = Stopwatch.GetTimestamp() + lag * Stopwatch.Frequency / 1000;
                Buffer.BlockCopy(buffer, 0, packet.Data, 0, size);
                queue.Add(packet);
            }
            catch (SocketException) { }
            catch (ObjectDisposedException) { return; }
            catch (InvalidOperationException) { return; }
        }
    }

    void Send(BlockingCollection<Packet> queue, Socket socket, Func<EndPoint> to)
    {
        foreach (Packet packet in queue.GetConsumingEnumerable())
        {
            while (!over && Stopwatch.GetTimestamp() < packet.Due)
                Thread.Sleep(1);

            try
            {
                socket.SendTo(packet.Data, to());
            }
            catch (SocketException) { }
            catch (ObjectDisposedException) { return; }
        }
    }
}
