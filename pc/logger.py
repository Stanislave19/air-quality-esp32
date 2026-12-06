"""Запис вимірювань з ESP32 (COM-порт) у SQLite і CSV.

Запуск:  python pc/logger.py COM3
Зупинка: Ctrl+C. Дані дописуються. Якщо кабель випав, скрипт сам перепідключається.
Формат рядка від плати: ms,eco2,tvoc,aqi,temp,rh,level,valid
  level -1 = дані ще недостовірні (розігрів/старт сенсора), valid = флаг ENS160:
  0 норма, 1 розігрів, 2 початковий запуск, 3 некоректний вихід (або помилка I2C).
Час (UTC) ставить ПК, бо в ESP32 немає годинника.
"""
import csv, os, sqlite3, sys, time
from datetime import datetime, timezone

DB = os.path.join("data", "air.db")
CSV = os.path.join("data", "raw.csv")
FIELDS = ["ts_utc", "ms", "eco2", "tvoc", "aqi", "temp", "rh", "level", "valid"]


def parse_line(line):
    """Повертає (ms, eco2, tvoc, aqi, temp, rh, level, valid) або None для сміття/заголовка."""
    parts = line.strip().split(",")
    if len(parts) != 8:
        return None
    try:
        ms, eco2, tvoc, aqi, level, valid = (int(parts[i]) for i in (0, 1, 2, 3, 6, 7))
        temp, rh = float(parts[4]), float(parts[5])
    except ValueError:
        return None
    return ms, eco2, tvoc, aqi, temp, rh, level, valid


def open_db():
    os.makedirs("data", exist_ok=True)
    con = sqlite3.connect(DB)
    con.execute(
        "CREATE TABLE IF NOT EXISTS measurements ("
        "ts_utc TEXT NOT NULL, ms INTEGER, eco2 INTEGER, tvoc INTEGER, aqi INTEGER, "
        "temp REAL, rh REAL, level INTEGER, valid INTEGER)"
    )
    con.commit()
    return con


def main():
    import serial  # імпорт тут, щоб parse_line можна було тестувати без pyserial

    port = sys.argv[1] if len(sys.argv) > 1 else "COM3"
    if os.name == "nt":
        # не дати Windows заснути від бездіяльності, поки логер працює (ES_CONTINUOUS | ES_SYSTEM_REQUIRED)
        import ctypes
        ctypes.windll.kernel32.SetThreadExecutionState(0x80000000 | 0x00000001)
    con = open_db()
    new_csv = not os.path.exists(CSV)
    f = open(CSV, "a", newline="", encoding="utf-8")
    w = csv.writer(f)
    if new_csv:
        w.writerow(FIELDS)
    print(f"Пишу з {port} у {DB} та {CSV}. Ctrl+C - зупинити.")
    n = 0
    last_ms = None
    while True:
        try:
            ser = serial.Serial()
            ser.port, ser.baudrate, ser.timeout = port, 115200, 2
            # DTR/RTS керують EN/IO0 через схему автоскидання: не смикати їх, інакше ESP32 перезапуститься
            ser.dtr = False
            ser.rts = False
            ser.open()
            with ser:
                while True:
                    rec = parse_line(ser.readline().decode("utf-8", errors="ignore"))
                    # той самий ms = повтор того самого рядка (бачили після відкриття порту), не пишемо
                    if rec is None or rec[0] == last_ms:
                        continue
                    last_ms = rec[0]
                    ts = datetime.now(timezone.utc).isoformat(timespec="seconds")
                    row = (ts,) + rec
                    con.execute("INSERT INTO measurements VALUES (?,?,?,?,?,?,?,?,?)", row)
                    con.commit()
                    w.writerow(row); f.flush()
                    n += 1
                    if n % 12 == 1:  # раз на хвилину показуємо, що живе
                        print(row)
        except serial.SerialException as e:
            print(f"Порт недоступний ({e}). Повтор через 10 с...")
            try:
                time.sleep(10)
            except KeyboardInterrupt:
                print(f"\nЗупинено. Записано рядків: {n}")
                break
        except KeyboardInterrupt:
            print(f"\nЗупинено. Записано рядків: {n}")
            break
    f.close(); con.close()


if __name__ == "__main__":
    main()
