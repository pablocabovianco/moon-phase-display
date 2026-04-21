from datetime import datetime, timezone
import math

# 1. Constantes astronómicas
SYNODIC_MONTH = 29.530588853           # Duración media de un ciclo, en días
HALF_CYCLE   = SYNODIC_MONTH / 2       # 14.7652944…
STEP         = SYNODIC_MONTH / 29      # 1.01829617… días por imagen

# 2. Fecha de referencia: Luna nueva 25-jun-2025 10:31 UTC
JD_NEW_2000 = 2460851.93819 

def julian_day(dt: datetime) -> float:
    """Convierte una fecha calendario a Día Juliano (UTC)."""
    if dt.tzinfo is None:
        dt = dt.replace(tzinfo=timezone.utc)
    y, m = dt.year, dt.month
    d = dt.day + dt.hour/24 + dt.minute/1440 + dt.second/86400
    if m <= 2:
        y -= 1
        m += 12
    A = y // 100
    B = 2 - A + (A // 4)
    jd = (math.floor(365.25 * (y + 4716))
          + math.floor(30.6001 * (m + 1))
          + d + B - 1524.5)
    return jd

def moon_image_index(date: datetime) -> int:
    """Devuelve un entero 1-29 que corresponde a moon_XX.png."""
    age = (julian_day(date) - JD_NEW_2000) % SYNODIC_MONTH          # 0 → Luna nueva
    shifted = (age + HALF_CYCLE)                                    # 0 → Luna llena
    index   = (int(shifted / STEP) + 1) % 29 + 1                          # 1-29, empieza llena
    return index

# Defino el main para pruebas
if __name__ == "__main__":
    # Ejemplo de uso
    test_date = datetime(2025, 7, 17, tzinfo=timezone.utc)
    index = moon_image_index(test_date)
    print(f"Índice de imagen lunar para {test_date.isoformat()}: {index}")