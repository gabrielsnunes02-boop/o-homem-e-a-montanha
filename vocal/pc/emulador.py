"""Usa o app instalado num emulador: cria perfil, liga o microfone, abre lições. Falha se o app cair ou mostrar erro."""
import os, re, subprocess, sys, time
import xml.etree.ElementTree as ET

APK, PASTA = sys.argv[1], sys.argv[2]
PACOTE = "com.gabrielnunes.vocal"
os.makedirs(PASTA, exist_ok=True)

def adb(*a, bruto=False):
    r = subprocess.run(["adb", *a], capture_output=True, timeout=90)
    return r.stdout if bruto else r.stdout.decode("utf8", "replace")

def tela():
    # Telas ao vivo mudam sem parar: o uiautomator às vezes desiste, então tenta de novo.
    for _ in range(6):
        adb("shell", "uiautomator", "dump", "/sdcard/t.xml")
        x = adb("exec-out", "cat", "/sdcard/t.xml")
        adb("shell", "rm", "-f", "/sdcard/t.xml")
        if x.startswith("<?xml"):
            return ET.fromstring(x)
        time.sleep(1)
    return None

def achar(texto, raiz):
    for n in raiz.iter("node") if raiz is not None else []:
        if n.get("text") == texto:
            a, b, c, d = map(int, re.findall(r"\d+", n.get("bounds")))
            return (a + c) // 2, (b + d) // 2

def tocar(texto, rolar=0):
    for i in range(rolar + 6):
        p = achar(texto, tela())
        if p:
            adb("shell", "input", "tap", str(p[0]), str(p[1])); time.sleep(1.2); return
        if i < rolar: adb("shell", "input", "swipe", "500", "1500", "500", "800", "300")
        time.sleep(0.7)
    foto("erro"); raise SystemExit(f"não achei o botão {texto!r}")

def foto(nome):
    open(f"{PASTA}/{nome}.png", "wb").write(adb("exec-out", "screencap", "-p", bruto=True))

def vivo(onde):
    if not adb("shell", "pidof", PACOTE).strip():
        registro(); raise SystemExit(f"o app caiu em: {onde}")

def registro():
    t = adb("logcat", "-d")
    open(f"{PASTA}/logcat.txt", "w").write(t)
    print("\n".join(l for l in t.splitlines() if "AndroidRuntime" in l or "FATAL" in l)[-4000:])

print(adb("install", "-r", APK))
adb("shell", "pm", "grant", PACOTE, "android.permission.RECORD_AUDIO")
adb("logcat", "-c")
adb("shell", "am", "start", "-W", "-n", f"{PACOTE}/.MainActivity"); time.sleep(5)
vivo("abertura"); foto("1-abertura")
campo = next(n for n in tela().iter("node") if n.get("class") == "android.widget.EditText")
a, b, c, d = map(int, re.findall(r"\d+", campo.get("bounds")))
adb("shell", "input", "tap", str((a + c) // 2), str((b + d) // 2)); time.sleep(1)
adb("shell", "input", "text", "Teste"); time.sleep(1); foto("2-nome")
adb("shell", "input", "keyevent", "111"); time.sleep(1)
tocar("Começar"); vivo("criar perfil"); foto("3-inicio")
tocar("Afinador"); time.sleep(4); vivo("afinador"); foto("4-afinador")
tocar("Voltar"); tocar("Medir minha voz"); tocar("Começar pela nota grave"); time.sleep(3); vivo("extensão"); foto("5-extensao")
tocar("Voltar"); tocar("Abrir lição"); tocar("Próximo"); tocar("Próximo"); tocar("Começar"); time.sleep(3); vivo("sopro"); foto("6-sopro")
tocar("Voltar"); tocar("Três notas que viram melodia", 6); tocar("Próximo"); foto("7-melodia")
tocar("Ouvir"); time.sleep(4); vivo("ouvir"); foto("8-ouvir")
tocar("Play"  if achar("Play", tela()) else "Parar"); 
if not achar("Pular", tela()): tocar("Play")
time.sleep(4); vivo("play"); foto("9-play")
adb("shell", "input", "keyevent", "3"); time.sleep(2)
adb("shell", "am", "start", "-W", "-n", f"{PACOTE}/.MainActivity"); time.sleep(2); vivo("voltar ao app"); foto("10-volta")
adb("shell", "am", "force-stop", PACOTE)
adb("shell", "am", "start", "-W", "-n", f"{PACOTE}/.MainActivity"); time.sleep(4)
r = tela()
if not achar("Teste", r): foto("erro"); raise SystemExit("o perfil não ficou gravado")
foto("11-perfil-gravado")
registro()
erros = [l for l in open(f"{PASTA}/logcat.txt") if "FATAL EXCEPTION" in l]
print("EMULADOR OK" if not erros else erros); sys.exit(bool(erros))
