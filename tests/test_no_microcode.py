"""No tracked file may hold 8BitDo's radio microcode: raw, enciphered as in their files, or written as base64 or hex. It is known here only by
hashes of pieces: plain, enciphered as in V1.00 and V1.01, and as in our complete image. So this needs none of its bytes. Made by: test_no_microcode.py --pieces V1.00.dat V1.01.dat"""
import base64, hashlib, random, re, subprocess, sys, unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent
PIECE, STEP = 32, 128                                       # so any STEP + PIECE bytes in a row hold a whole piece
PIECES = """
01587ff7b6cc 01726b0382ae 021a79e67468 034e71f5f65e 03efd0daaedb 0505668f8b33 054c57b4f403 0566d4a10a48 079cca7d7a30 09e3d78e84ba
0aef1a4a4239 0aff8bf2d369 0d6f3fb83837 0d823eafd315 0e249707eee9 0ebafa4cb4a1 0f45f14e9e74 10dd2fd75815 13e18a6d3068 1440e822ed73
15dee2b21021 1722895fb082 175c5183c903 177fbbcae60c 1818c9af7566 185efb296e73 19d08941e8c1 1aa6bed3ac96 1ad585b53019 1aeaf5e3dc16
1b8290b9a547 1dd358e4ec63 1e9a8b1bfb63 222b9a563305 224f5ef2d429 245a65aa7981 252bed93117d 257c7038d9e7 27bd8ec2c38f 281c220da80c
2b0272619ebd 2bc222ae45a8 2c2ec6d3547d 30825006dbae 30b02b70b2e4 30efcf9adc42 31ae31eb673c 31e7a9d8af2c 32515afcc420 328fee964c24
344eacb0d640 34bc5cdb12be 356c6e54cf4d 3576b65c1fba 359e53d4c8ef 3728ac52cbd6 37fe75638b43 38fb0d17da05 39af63c4d7f2 3cb7f633a0e2
3d005c45b835 3de8fffe59c3 3eb9a5342b7a 3fd21b4af345 405fecd9be42 416a36bbcc35 426698c16c4b 42c3c46c89f6 43f70a9ed5b9 47d93ebe77f0
47dce136b83e 4a23fb070614 4a53192de514 4b4c3007fe72 4c1c27c1766a 4c9fb9ff4b24 4ccf540f7aff 4eb4ab5613bc 4ee8f0c9a53f 4fdb364f7d87
500908ef8cd2 5086929a127b 50def64ec78d 5285f2c05408 5383d5255f7b 53aff9e1f9c6 53b5a4bae5a8 58f47b65c90e 59585e78314a 59ee57893bb8
5be824eb0ce1 5da4bd085f2e 5f0181b0ab03 600958c0619b 601c9eeb4df5 652768c774fd 655c64e9236f 671feb66e56c 68a5b3797e3c 68d5d5bee71f
692dd09e0962 69401f9fa1b7 697c1914d274 6aa100759e0b 6afaa0aa6bec 6deea1aa5420 6e3834f808da 6f9de1e1bcfd 71e12398d8e4 7235d5837ea3
72d7c7d876f4 72e0f11dc7ab 73fcda819582 7422e6d442b4 755156e3e68f 7592b2e1ed1c 75b86a281cb2 773c0d88dc4f 77d22105aaa4 79605f70b3ab
7b0e9283f8cd 7ea145b00ce1 7eb4d5664de4 7f23a9705a56 800a1364898a 80cde10e3f91 83efb6a8e3e1 84273b704668 84585b71593d 85404f3e5bee
878fcd27f224 87fd2aa77c2c 88a79445f015 88b485f182c9 8ae5a96a848c 8b25920c22ff 8c256ee0d307 8fc074d6e4f3 8fff4f581f27 907b8012a578
90f29388aba5 923bc76dca54 923cb7a6215e 92519cb4e3ce 934e965ba575 9402e7710949 94174867a2a5 95542138a797 9600357c71f3 9724514d4e30
979168af382f 97bfcd5fc91c 97e697aed506 981a6b9a3a5c 9836fcff4973 98539a064595 988ea6bab43b 9a203e3d85c3 9b55ff5c936e 9ba55cac0967
9dd84a830b46 a00ae83e49de a0ced106dcbb a2d35198f968 a403a6f87761 a6258347bb28 a6990d76be3c a7863b4dec8e a7940d4d8f08 a7eede04d98e
a7fd6e0a559a a8c1b57f9ec0 a8e0a0814503 a8ea8f039733 a9715f46aaab a9b62ac94b89 ab503765499f acdca15148a6 ad13b6a6a9c9 b0ae4f44b3e5
b2291f0799a3 b3088e3f992d b49219dcf74b b6108eba5303 b8a4b064ca2c b9c4ae7dff94 b9fa5da654e3 ba1b65e7c4de ba9637680f96 bc45a79b4274
bd02045a8fdb be14c7abf207 be332871cd88 be9b7b1a6f43 bff96e82e871 c13332509792 c18a417a9e14 c248107ae29e c2b44ec18847 c4ac29e2eb6d
c4e15d14f86a c528498776db c59c0fdc3eb5 c625856748c0 c64154e1eea1 c6e3e008db60 c7729aa9ca78 c91742307565 c9de7f317ee5 ca18b59c01bd
cacba792322c cde501b20ce9 ceaaade9330c cedd7fc72ecd d01a0345c55d d0a58814e1c1 d0c4f6e83242 d265a60b2ecd d31460870472 d49427756871
d7fc850773d8 d92d6a3e40ec d97261795fb0 d9807af6e0b5 dc8e3e3a7658 dcac36511718 dd66becba8a8 de70158af01e de751e124995 deaaad1259a6
e1d89c7f0e43 e249a1a5af8a e431ea780322 e4ca2f678dec e86be173000f e9a5cc971754 eab225087a55 ec465691ce62 ed73006299cb ef32ca8b4c99
f0294b505094 f35c83ef7698 f8c34a0f9283 fa5c5f31627c fae26d4e8454 fae64c467ecb fc0719e37d48 fd78c74a083e fdc352fc1690 ff0f7243bec4
ff63bacf06b1
"""


def digest(data):
    return hashlib.blake2b(data, digest_size=6).hexdigest()


def pieces(blob):
    """Not those that are nearly all the same byte: they could be anybody's."""
    cut = (blob[i:i + PIECE] for i in range(0, len(blob) - PIECE + 1, STEP))
    return {digest(p) for p in cut if len(set(p)) >= 12}


def forms(data):
    """The file as it is, and what is written in it as text."""
    yield data
    for run in re.findall(rb"[A-Za-z0-9+/]{200,}", data):
        for at in range(4):
            part = run[at:]
            yield base64.b64decode(part[:len(part) // 4 * 4])
    listed = b"".join(re.findall(rb"0x([0-9a-fA-F]{2})\b", data))
    for run in (listed, *re.findall(rb"(?:[0-9a-fA-F]{2}[ \t]?){64,}", data)):
        yield bytes.fromhex(re.sub(rb"\s", b"", run).decode())


def holds(data, known):
    return any(digest(form[i:i + PIECE]) in known for form in forms(data) for i in range(len(form) - PIECE + 1))


class T(unittest.TestCase):
    def test_tracked_files(self):
        known = set(PIECES.split())
        self.assertGreater(len(known), 100)
        listed = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, capture_output=True, check=True).stdout.decode().split("\0")
        found = [n for n in listed if n and (ROOT / n).is_file() and holds((ROOT / n).read_bytes(), known)]
        self.assertEqual(found, [], "8BitDo's microcode must not be in git")

    def test_the_search(self):
        blob = random.Random(1).randbytes(1000)
        known, part = pieces(blob), blob[300:300 + STEP + PIECE]
        text = base64.b64encode(b"x" + blob)
        for data in (b"abc" + part, b'const A = "' + text + b'";', part.hex().encode(), part.hex(" ").encode(), b", ".join(b"0x%02X" % b for b in part)):
            self.assertTrue(holds(data, known))
        self.assertFalse(holds(random.Random(2).randbytes(5000), known))

    def test_the_private_files_are_ignored(self):
        for name in ("web/ultimate3c-full.js", "build/private/ultimate3c-full.bin", "vendor/stock-firmware/x.dat"):
            self.assertEqual(subprocess.run(["git", "check-ignore", "-q", name], cwd=ROOT).returncode, 0, name)


def print_pieces(files):
    sys.path.insert(0, str(ROOT / "tools"))
    import pad_flash
    import radio_blob
    known = set()
    for name in files:
        raw = Path(name).read_bytes()
        blob = radio_blob.extract(raw)
        at = 28 + radio_blob.cryptdo8.decrypt_section(raw, radio_blob.cryptdo8.parse_image(raw)[0], radio_blob.cryptdo8.CIPHERS["yichip"]).find(blob)
        known |= pieces(blob) | pieces(raw[at:at + len(blob)])
        ours = pad_flash.encipher((b"\xFF" * pad_flash.MICROCODE_AT + blob).ljust(pad_flash.pr.OFFSETS.stop, b"\xFF"))
        known |= pieces(ours[pad_flash.MICROCODE_AT:pad_flash.MICROCODE_AT + len(blob)])
    line = sorted(known)
    print("\n".join(" ".join(line[i:i + 10]) for i in range(0, len(line), 10)))


if __name__ == "__main__":
    if sys.argv[1:2] == ["--pieces"]:
        print_pieces(sys.argv[2:])
    else:
        unittest.main()
