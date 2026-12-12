// PC version: listens to Bluetooth LE adverts through Windows and prints one
// line per advert for awaywatch-pc.exe (pc/src/ble_pc.cpp):
//   A <address, 12 hex> <0 public | 1 random> <rssi> <payload hex, AD structures>
//   R <watcher status>        S <stop reason>
// Passive only: it never sends scan requests, never connects. It ends when its
// input closes (awaywatch-pc.exe also keeps it in a job that ends with it).
// Built by pc\build.ps1 with the .NET Framework's csc.exe.
using System;
using Windows.Storage.Streams;
using System.Text;
using Windows.Devices.Bluetooth.Advertisement;

static class BleHelper {
  static readonly object Gate = new object();

  static void Main() {
    var w = new BluetoothLEAdvertisementWatcher();
    w.ScanningMode = BluetoothLEScanningMode.Passive;
    w.Received += (s, e) => {
      var sb = new StringBuilder(80);
      foreach (var sec in e.Advertisement.DataSections) {
        var d = new byte[sec.Data.Length];
        DataReader.FromBuffer(sec.Data).ReadBytes(d);
        if (d.Length > 253) continue;
        sb.Append((d.Length + 1).ToString("x2")).Append(sec.DataType.ToString("x2"));
        foreach (byte b in d) sb.Append(b.ToString("x2"));
      }
      int type = e.BluetoothAddressType == Windows.Devices.Bluetooth.BluetoothAddressType.Random ? 1 : 0;
      string line = "A " + e.BluetoothAddress.ToString("x12") + " " + type + " " + e.RawSignalStrengthInDBm + " " + sb;
      lock (Gate) {
        Console.Out.WriteLine(line);
        Console.Out.Flush();
      }
    };
    w.Stopped += (s, e) => {
      lock (Gate) {
        Console.Out.WriteLine("S " + e.Error);
        Console.Out.Flush();
      }
    };
    w.Start();
    lock (Gate) {
      Console.Out.WriteLine("R " + w.Status + " " + w.ScanningMode);
      Console.Out.Flush();
    }
    while (Console.In.ReadLine() != null) {
    }
    w.Stop();
  }
}
