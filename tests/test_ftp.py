# SPDX-License-Identifier: GPL-3.0-or-later
"""Tries the FTP server with Python's client and with raw commands. Usage: test_ftp.py ftp_host"""
import ftplib, io, os, socket, subprocess, sys, tempfile, threading, time, unittest

HOST = sys.argv.pop(1)


def free_port():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


class Ftp(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.top = self.folder.name
        self.hdd, self.memory = (os.path.join(self.top, name) for name in ("disk", "memory"))
        os.mkdir(self.hdd), os.mkdir(self.memory)
        with open(os.path.join(self.top, "outside.txt"), "w") as file:
            file.write("private")
        self.port = free_port()
        self.server = subprocess.Popen([HOST, str(self.port), self.hdd, self.memory], stdin=subprocess.PIPE)

    def tearDown(self):
        start = time.monotonic()
        self.server.stdin.close()
        self.assertEqual(self.server.wait(10), 0)
        self.assertLess(time.monotonic() - start, 3)
        self.folder.cleanup()

    def connect(self, login=True):
        for _ in range(100):
            try:
                ftp = ftplib.FTP()
                ftp.connect("127.0.0.1", self.port, timeout=10)
                break
            except ConnectionRefusedError:
                time.sleep(0.02)
        if login:
            ftp.login("xtreme", "secret-1")
        return ftp

    def test_files(self):
        ftp = self.connect()
        self.assertEqual(sorted(ftp.nlst("/")), ["Hdd1", "OnBoardMU"])
        data = os.urandom(3_000_001)
        ftp.mkd("/Hdd1/Games")
        ftp.cwd("/hdd1/Games")
        ftp.storbinary("STOR game one.xex", io.BytesIO(data))
        with open(os.path.join(self.hdd, "Games", "game one.xex"), "rb") as file:
            self.assertEqual(file.read(), data)
        self.assertEqual(ftp.size("game one.xex"), len(data))
        back = io.BytesIO()
        ftp.retrbinary("RETR game one.xex", back.write)
        self.assertEqual(back.getvalue(), data)
        back = io.BytesIO()
        ftp.retrbinary("RETR game one.xex", back.write, rest=2_999_000)
        self.assertEqual(back.getvalue(), data[2_999_000:])
        ftp.storbinary("STOR game one.xex", io.BytesIO(data[1000:]), rest=1000)
        ftp.storbinary("APPE game one.xex", io.BytesIO(b"tail"))
        with open(os.path.join(self.hdd, "Games", "game one.xex"), "rb") as file:
            self.assertEqual(file.read(), data + b"tail")
        ftp.storbinary("STOR game one.xex", io.BytesIO(b"short"))
        self.assertEqual(ftp.size("game one.xex"), 5)
        ftp.storbinary("STOR empty", io.BytesIO())
        self.assertEqual(ftp.size("empty"), 0)
        self.assertEqual({name: (facts["type"], facts["size"]) for name, facts in ftp.mlsd()},
            {"game one.xex": ("file", "5"), "empty": ("file", "0")})
        lines = []
        ftp.retrlines("LIST -la", lines.append)
        self.assertRegex(sorted(lines)[1], r"^-rw-rw-rw- +1 xtreme xtreme +5 \w{3} \d\d \d\d:\d\d game one\.xex$")
        ftp.rename("empty", "/Hdd1/Games/moved")
        ftp.delete("moved")
        with self.assertRaises(ftplib.error_perm):
            ftp.rmd("/Hdd1/Games")
        ftp.delete("game one.xex")
        ftp.cwd("/")
        ftp.rmd("/Hdd1/Games")
        self.assertEqual(os.listdir(self.hdd), [])
        ftp.quit()

    def test_nothing_without_the_password(self):
        ftp = self.connect(login=False)
        for command in ("PWD", "PASV", "EPSV", "LIST", "RETR /Hdd1/x", "STOR /Hdd1/x", "DELE /Hdd1/x", "SITE RESTART"):
            with self.assertRaisesRegex(ftplib.error_perm, "^530"):
                ftp.sendcmd(command)
        for user, password in (("xtreme", ""), ("", "secret-1"), ("anonymous", "a@b")):
            with self.assertRaises((ftplib.error_perm, ftplib.error_temp)):
                ftp.login(user, password)
        with self.assertRaises((EOFError, OSError)):
            ftp.sendcmd("NOOP")
        ftp = self.connect()
        ftp.sendcmd("USER xtreme")  # starting over logs out
        with self.assertRaisesRegex(ftplib.error_perm, "^530"):
            ftp.sendcmd("PWD")

    def test_no_way_out(self):
        ftp = self.connect()
        for path in ("../outside.txt", "/../outside.txt", "/Hdd1/../../outside.txt", "/Hdd1/../outside.txt", "/Hdd1/..\\outside.txt",
                self.top + "/outside.txt", "/Hdd1/x:y", "outside.txt", "/disk/x", "/Usb0/x"):
            for command in ("RETR", "SIZE", "DELE", "RNFR", "MKD", "STOR"):
                with self.assertRaises(ftplib.error_perm, msg=f"{command} {path}"):
                    ftp.sendcmd(f"{command} {path}")
        for path in ("/", "/Hdd1", "/Hdd1/", "/OnBoardMU/.", ""):
            for command in ("DELE", "RMD", "RNFR", "MKD", "STOR"):
                with self.assertRaises(ftplib.error_perm, msg=f"{command} {path}"):
                    ftp.sendcmd(f"{command} {path}")
        ftp.cwd("/Hdd1/../../../OnBoardMU/../..")
        self.assertEqual(ftp.pwd(), "/")
        self.assertTrue(os.path.exists(os.path.join(self.top, "outside.txt")))
        self.assertEqual(os.listdir(self.hdd) + os.listdir(self.memory), [])

    def test_bad_input(self):
        ftp = self.connect()
        for command in ("", " ", "REST -1", "REST 1x", "REST 99999999999999999999999", "RNTO x", "PORT 127,0,0,1,0,80", "SITE NOPE",
                "RETR /Hdd1/\x01", "XYZ", "RETR"):
            with self.assertRaises((ftplib.error_perm, ftplib.error_temp), msg=command):
                ftp.sendcmd(command)
        self.assertTrue(ftp.sendcmd("SITE RESTART").startswith("200"))
        ftp.sock.sendall(b"A" * 5000)
        with self.assertRaises((EOFError, OSError)):
            ftp.getresp(), ftp.getresp()

    def test_many_clients(self):
        clients = [self.connect() for _ in range(6)]
        with self.assertRaisesRegex(ftplib.error_temp, "^421"):
            self.connect()
        data = [os.urandom(2_000_000) for _ in clients]
        threads = [threading.Thread(target=ftp.storbinary, args=(f"STOR /Hdd1/{i}", io.BytesIO(data[i])))
            for i, ftp in enumerate(clients)]
        [thread.start() for thread in threads], [thread.join() for thread in threads]
        for i, expected in enumerate(data):
            with open(os.path.join(self.hdd, str(i)), "rb") as file:
                self.assertEqual(file.read(), expected)
        [ftp.quit() for ftp in clients]
        time.sleep(0.6)
        self.connect().quit()

    def test_cut_upload_can_go_on(self):
        ftp = self.connect()
        data = os.urandom(1_000_000)
        connection = ftp.transfercmd("STOR /Hdd1/part")
        connection.sendall(data[:600_000])
        connection.close()
        ftp.voidresp()
        have = ftp.size("/Hdd1/part")
        self.assertEqual(have, 600_000)
        ftp.storbinary("STOR /Hdd1/part", io.BytesIO(data[have:]), rest=have)
        with open(os.path.join(self.hdd, "part"), "rb") as file:
            self.assertEqual(file.read(), data)

    def test_stops_in_the_middle(self):
        ftp = self.connect()
        self.stalled = ftp.transfercmd("STOR /Hdd1/part")  # tearDown stops the server while this waits
        self.stalled.sendall(b"x" * 1000)
        self.addCleanup(self.stalled.close)


unittest.main()
