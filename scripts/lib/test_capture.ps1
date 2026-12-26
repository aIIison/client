# The top-down 32-bit BMPs from p2sr_test_capture (ui/render/save_back_buffer.cpp).
# The first pixel after the two headers is the top left one, in BGRA order.
class TestCapture {
    [int]$Width
    [int]$Height
    hidden [byte[]]$Bytes

    TestCapture([string]$Path) {
        $image = [IO.File]::ReadAllBytes($Path)
        if ($image.Length -lt 54 -or $image[0] -ne 66 -or $image[1] -ne 77 -or
            [BitConverter]::ToInt32($image, 10) -ne 54 -or [BitConverter]::ToInt32($image, 14) -ne 40 -or
            [BitConverter]::ToInt16($image, 28) -ne 32 -or [BitConverter]::ToInt32($image, 30) -ne 0) {
            throw "Not a 32-bit game capture: $Path"
        }

        $this.Width = [BitConverter]::ToInt32($image, 18)
        $this.Height = -[BitConverter]::ToInt32($image, 22)
        if ($this.Width -le 0 -or $this.Height -le 0 -or $image.Length -ne 54 + 4L * $this.Width * $this.Height) {
            throw "Unexpected game capture dimensions: $Path"
        }
        $this.Bytes = $image
    }

    [hashtable] GetPixel([int]$x, [int]$y) {
        $offset = 54 + 4 * ($y * $this.Width + $x)
        return @{ R = [int]$this.Bytes[$offset + 2]; G = [int]$this.Bytes[$offset + 1]; B = [int]$this.Bytes[$offset] }
    }
}
