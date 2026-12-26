using System;
using System.IO;

// how bright parts of a QOI picture are, one of p2sr_test_record's (https://qoiformat.org). C# 5, for Windows
// PowerShell 5.1's compiler.
public static class QoiPicture
{
    const int HeaderBytes = 14;

    // the mean brightness, 0 to 255, of each box: left, top, right and bottom, as parts of the picture's size.
    public static double[] Brightness(string path, double[][] boxes)
    {
        byte[] file = File.ReadAllBytes(path);
        if (file.Length < HeaderBytes || file[0] != 'q' || file[1] != 'o' || file[2] != 'i' || file[3] != 'f')
            throw new InvalidDataException(path + " is no QOI picture");

        int width = ReadSize(file, 4);
        int height = ReadSize(file, 8);
        byte[] grey = ReadGrey(file, width * height);

        var means = new double[boxes.Length];
        for (int i = 0; i < boxes.Length; ++i)
            means[i] = Mean(grey, width, height, boxes[i]);

        return means;
    }

    static int ReadSize(byte[] file, int at)
    {
        return file[at] << 24 | file[at + 1] << 16 | file[at + 2] << 8 | file[at + 3];
    }

    static double Mean(byte[] grey, int width, int height, double[] box)
    {
        long sum = 0;
        long count = 0;
        for (int y = (int)(box[1] * height); y < (int)(box[3] * height); ++y)
        {
            for (int x = (int)(box[0] * width); x < (int)(box[2] * width); ++x, ++count)
                sum += grey[y * width + x];
        }

        return count == 0 ? 0.0 : (double)sum / count;
    }

    // every pixel as its brightness.
    static byte[] ReadGrey(byte[] file, int pixels)
    {
        var grey = new byte[pixels];
        var seen = new byte[64 * 4];
        var pixel = new byte[] { 0, 0, 0, 255 };
        int at = HeaderBytes;

        for (int i = 0; i < pixels; )
        {
            int run = ReadPixel(file, ref at, pixel, seen);
            int slot = (pixel[0] * 3 + pixel[1] * 5 + pixel[2] * 7 + pixel[3] * 11) % 64 * 4;
            Array.Copy(pixel, 0, seen, slot, 4);

            var bright = (byte)((pixel[0] * 299 + pixel[1] * 587 + pixel[2] * 114) / 1000);
            for (; run > 0 && i < pixels; --run)
                grey[i++] = bright;
        }

        return grey;
    }

    // the next colour; returns for how many pixels it stays.
    static int ReadPixel(byte[] file, ref int at, byte[] pixel, byte[] seen)
    {
        int tag = file[at++];
        if (tag >= 0xfe)
        {
            int channels = tag == 0xff ? 4 : 3;
            Array.Copy(file, at, pixel, 0, channels);
            at += channels;
            return 1;
        }

        int value = tag & 63;
        switch (tag >> 6)
        {
            case 0:
                Array.Copy(seen, value * 4, pixel, 0, 4);
                return 1;
            case 1:
                Add(pixel, (value >> 4) - 2, (value >> 2 & 3) - 2, (value & 3) - 2);
                return 1;
            case 2:
                int green = value - 32;
                int others = file[at++];
                Add(pixel, green - 8 + (others >> 4), green, green - 8 + (others & 15));
                return 1;
            default:
                return value + 1;
        }
    }

    static void Add(byte[] pixel, int red, int green, int blue)
    {
        pixel[0] = (byte)(pixel[0] + red);
        pixel[1] = (byte)(pixel[1] + green);
        pixel[2] = (byte)(pixel[2] + blue);
    }
}
