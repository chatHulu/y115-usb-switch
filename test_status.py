import unittest
from tools.status import verify

OFF = "OK STATUS mode=OFF ctl=MCU target=OFF busy=0 en=0 sel=0 conflict=0 usb_cfg=1 phase=0 saved=OFF"


class TestStatus(unittest.TestCase):
    def test_three_modes(self):
        for mode, sel in (("OFF",0), ("CHG",0), ("DATA",1)):
            line = OFF.replace("OFF",mode).replace("sel=0",f"sel={sel}")
            if mode != "OFF":
                line = line.replace("phase=0","phase=5").replace("en=0","en=1")
            v = verify(line + " future=1\r\n", mode)
            self.assertTrue(v["control_ok"])
            self.assertFalse(v["contacts_verified"] or v["aux_verified"] or v["data_verified"])

    def test_missing(self):
        for token in OFF.split()[2:]:
            self.assertFalse(verify(OFF.replace(" "+token,""),"OFF")["control_ok"])

    def test_mismatch(self):
        for field in ("mode=CHG","busy=1","ctl=MANUAL","conflict=1","saved=ERR",
                      "phase=1","target=DATA","usb_cfg=0","en=1","sel=1"):
            k = field.split("=")[0]
            s = " ".join(field if tok.startswith(k+"=") else tok for tok in OFF.split())
            self.assertIn(k,verify(s,"OFF")["mismatches"])

    def test_invalid(self):
        for bad in ("OK OFF", OFF+" mode=OFF", OFF+" broken", OFF+"\n"+OFF, OFF+" x="+"1"*4097):
            with self.assertRaises(ValueError):
                verify(bad,"OFF")


if __name__ == "__main__":
    unittest.main()
