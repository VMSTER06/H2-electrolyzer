"""Перечень элементов (ПЭ3) и ведомость документов (Д1), А4, по образцу кафедры."""
import io, re, sys
from eskd import Sheet, LW_MAIN, LW_THIN, font, DPI, save_lossless_pdf

DES = 'ГУИР.6-05-0611-05.114'
BASE = dict(developer='Мурачев', checker='Селезнев', liter='У', org='БГУИР, гр. 434701')
NAME = 'Микропроцессорное устройство\nдистанционного управления объектом\n'

PE = [  # (поз. обозначение, наименование, кол., примечание); None = пустая строка, ('#', 'Заголовок') = группа
    ('#', 'Модули'),
    ('A1', 'Модуль ключа AOD4184A', '1', ''),
    ('A2', 'Модуль понижающего преобразователя LM2596', '1', ''),
    ('A3, A7', 'Радиомодуль nRF24L01+', '2', ''),
    ('A4', 'Модуль датчика наклона GY-521', '1', ''),
    ('A5', 'Модуль заряда аккумулятора TP4056', '1', ''),
    ('A6', 'Модуль повышающего преобразователя MT3608', '1', ''),
    None,
    ('BK1', 'Датчик температуры DS18B20 в гильзе', '1', ''),
    None,
    ('BP1', 'Датчик давления Xidibei XDB303, 0–10 бар', '1', ''),
    None,
    ('C1, C2', 'Конденсатор К50-35-16 В-470 мкФ ±20 %', '2', ''),
    None,
    ('DD1, DD2', 'Плата ESP32 DevKit v1 (ESP32-WROOM-32)', '2', '38 выводов'),
    None,
    ('GB1', 'Аккумулятор Li-Pol 3,7 В, 1500 мА·ч', '1', ''),
    None,
    ('HA1, HA2', 'Излучатель звуковой пассивный Murata PKM13EPYH4000-A0', '2', ''),
    None,
    ('#', 'Индикаторы'),
    ('HG1', 'Индикатор LCD2004 с переходником PCF8574', '1', ''),
    ('HG2', 'Индикатор OLED SSD1306, 128×64', '1', ''),
    None,
    ('K1', 'Модуль реле SRD-05VDC-SL-C, 4 канала', '1', ''),
    None,
    ('#', 'Вентиляторы'),
    ('M1', 'Вентилятор DeTech DT-CF12025BK, 120 мм, 12 В', '1', 'выводной'),
    ('M2', 'Вентилятор Sunon MF40101V2-1000U-A99, 40 мм, 12 В', '1', 'корпусный'),
    None,
    ('#', 'Резисторы'),
    ('R1, R3, R9', 'Резистор С2-23-0,25 Вт-10 кОм ±5 %', '3', ''),
    ('R2', 'Резистор С2-23-0,25 Вт-20 кОм ±5 %', '1', ''),
    ('R4', 'Резистор С2-23-0,25 Вт-100 Ом ±5 %', '1', ''),
    ('R5, R6, R8, R10...R12', 'Резистор С2-23-0,25 Вт-220 Ом ±5 %', '6', ''),
    ('R7', 'Резистор С2-23-0,25 Вт-4,7 кОм ±5 %', '1', ''),
    None,
    ('SA1, SA2', 'Выключатель клавишный KCD1-101, 6 А', '2', ''),
    None,
    ('SB1...SB11', 'Кнопка тактовая Omron B3F-1000, 6×6×4,3 мм, 24 В, 50 мА', '11', ''),
    None,
    ('#', 'Светодиоды'),
    ('VD1', 'Светодиод Kingbright WP7104ID, красный, 3 мм', '1', ''),
    ('VD2, VD4', 'Светодиод Kingbright WP7104GD, зеленый, 3 мм', '2', ''),
    ('VD3, VD5', 'Светодиод Kingbright WP7104QBC/D, синий, 3 мм', '2', ''),
    ('VD6', 'Светодиод Kingbright WP7104YD, желтый, 3 мм', '1', ''),
    None,
    ('XS1', 'Разъем питания Amass XT60 (гнездо)', '1', ''),
]


def _format_pe(rows, body_h=2.6, name_max_mm=106.5, pos_max_mm=19.0):
    """Форматирование строк ПЭ3 по ГОСТ 2.701-2008 с единым кеглем body_h (без сжатия шрифта):
    - параметры в наименовании — через запятую;
    - единицы измерения не отрываются от чисел (СТП 01-2024);
    - диапазоны (SB1...SB11) не разрываются."""
    s_tmp = Sheet(210, 297)
    K = DPI / 25.4
    f = font(body_h, True)
    tw = lambda t: s_tmp.d.textlength(t, font=f) / K

    def wrap_words(txt, max_mm):
        # не отрывать единицы измерения от чисел (СТП 01-2024)
        txt = re.sub(r'(\d)\s+(В|А|мА|мА·ч|Вт|Ом|кОм|мкФ|мм|бар|%|канала)(?!\w)', '\\1\u00A0\\2', txt)
        if tw(txt) <= max_mm:
            return [txt]
        lines, cur = [], ''
        for w in txt.split(' '):
            cand = (cur + ' ' + w).strip()
            if tw(cand) <= max_mm or not cur:
                cur = cand
            else:
                lines.append(cur); cur = w
        if cur:
            lines.append(cur)
        return lines

    def wrap_pos(pos):
        if tw(pos) <= pos_max_mm:
            return [pos]
        if ',' in pos:
            parts = [p.strip() for p in re.split(r',\s*', pos)]
            lines, cur = [], []
            for i, p in enumerate(parts):
                sep = ',' if i < len(parts) - 1 else ''
                cand = ', '.join(cur + [p]) + sep
                if tw(cand) <= pos_max_mm or not cur:
                    cur.append(p)
                else:
                    lines.append(', '.join(cur) + ',')
                    cur = [p]
            if cur:
                lines.append(', '.join(cur))
            return lines
        return [pos]

    out = []
    for r in rows:
        if r is None or r[0] == '#':
            out.append(r); continue
        name = re.sub(r'^(Резистор С2-23|Конденсатор К50-35)-(.+?)-(\d)', r'\1, \2, \3', r[1])
        p_lines = wrap_pos(r[0])
        n_lines = wrap_words(name, name_max_mm)
        m = max(len(p_lines), len(n_lines))
        for i in range(m):
            out.append((
                p_lines[i] if i < len(p_lines) else '',
                n_lines[i] if i < len(n_lines) else '',
                r[2] if i == 0 else '',
                r[3] if i == 0 else '',
            ))
    return out


PE = _format_pe(PE)


def table_page(s, cols, heads, rows, y_top, y_bot, rh=8.0, hh=15.0, first=True, body_h=2.6, head_h=2.5, group_h=2.8):
    x0 = s.fx
    W = sum(cols)
    s.line([(x0, y_top + hh), (x0 + W, y_top + hh)], LW_MAIN)
    x = x0
    for idx, (w, h) in enumerate(zip(cols, heads)):
        s.text_fit(x + w / 2, y_top + hh / 2, w - (4 if w > 20 else 1.0), h, head_h)
        x += w
        if idx < len(cols) - 1:
            s.line([(x, y_top), (x, y_bot)], LW_MAIN)
    n = int((y_bot - y_top - hh) // rh)
    for i in range(1, n + 1):
        if y_bot - (y_top + hh + i * rh) < 3: continue   # не дублировать верхнюю линию основной надписи
        s.line([(x0, y_top + hh + i * rh), (x0 + W, y_top + hh + i * rh)], LW_THIN)
    take = min(n, len(rows))
    if len(rows) > take and take > 0 and rows[take - 1] is not None and rows[take - 1][0] == '#':
        take -= 1   # не оставлять заголовок группы («Вентиляторы» и т.п.) висячим внизу листа
    used = 0
    for i, r in enumerate(rows[:take]):
        yy = y_top + hh + i * rh + rh / 2 + 0.6
        used += 1
        if r is None: continue
        if r[0] == '#':
            xc = x0 + cols[0] + cols[1] / 2
            s.text(xc, yy, r[1], group_h)
            tw = s.d.textlength(r[1], font=font(group_h)) / (DPI / 25.4)
            s.line([(xc - tw / 2, yy + 2.4), (xc + tw / 2, yy + 2.4)], 0.25)
            continue
        x = x0
        for j, (w, v) in enumerate(zip(cols, r)):
            if v:
                if j == 1: s.text(x + 1.5, yy, v, body_h, 'lm')
                else: s.text(x + w / 2, yy, v, body_h)
            x += w
    return used


def perechen(out):
    cols, heads = [20, 110, 10, 45], ['Поз.\nобозначение', 'Наименование', 'Кол.', 'Примечание']
    pages = []
    rows = list(PE)
    sheet_no = 1
    total = 2
    while rows:
        s = Sheet(210, 297); s.frame(DES + ' ПЭ3', box=False)
        if sheet_no == 1:
            yb = s.stamp_form2(dict(BASE, designation=DES + ' ПЭ3', name=NAME + 'Перечень элементов',
                                    sheet='1', sheets=str(total)))
        else:
            yb = s.stamp_form2a(dict(designation=DES + ' ПЭ3', sheet=str(sheet_no)))
        used = table_page(s, cols, heads, rows, s.fy, yb)
        rows = rows[used:]
        while rows and rows[0] is None: rows = rows[1:]   # лист не начинается с пустой строки
        pages.append(s); sheet_no += 1
    save_lossless_pdf(out + '.pdf', pages)
    for i, p in enumerate(pages): p.save(f'{out}_{i + 1}.png')
    return len(pages)


def vedomost(out, pz_pages):
    cols, heads = [70, 85, 30], ['Обозначение', 'Наименование', 'Примечание']
    rows = [None, ('#', 'Графические документы'), None,
            (DES + ' Э1', 'Микропроцессорное устройство', 'А3'),
            ('', 'дистанционного управления объектом.', ''), ('', 'Схема электрическая структурная', ''), None,
            (DES + ' Э2', 'Микропроцессорное устройство', 'А3'),
            ('', 'дистанционного управления объектом.', ''), ('', 'Схема электрическая', ''), ('', 'функциональная', ''), None,
            (DES + ' Э3', 'Микропроцессорное устройство', 'А3, 2 листа'),
            ('', 'дистанционного управления объектом.', ''), ('', 'Схема электрическая', ''), ('', 'принципиальная', ''), None,
            (DES + ' ПД1', 'Микропроцессорное устройство', 'А3'),
            ('', 'дистанционного управления объектом.', ''), ('', 'Схема программы', ''), None,
            ('#', 'Текстовые документы'), None,
            ('БГУИР КП 6-05-0611-05 114 ПЗ', 'Микропроцессорное устройство', f'{pz_pages} с.' if pz_pages else ''),
            ('', 'дистанционного управления объектом.', ''), ('', 'Пояснительная записка', ''), None,
            (DES + ' ПЭ3', 'Микропроцессорное устройство', '2 с.'),
            ('', 'дистанционного управления объектом.', ''), ('', 'Перечень элементов', '')]
    s = Sheet(210, 297); s.frame(DES + ' Д1', box=False)
    yb = s.stamp_form2(dict(BASE, designation=DES + ' Д1', name=NAME + 'Ведомость документов', sheet='1', sheets='1'))
    table_page(s, cols, heads, rows, s.fy, yb, rh=7.5, hh=12, body_h=2.6, head_h=2.8, group_h=2.8)
    save_lossless_pdf(out + '.pdf', [s])
    s.save(out + '.png')


if __name__ == '__main__':
    out = sys.argv[1]
    n = perechen(out + '_ПЭ3')
    vedomost(out + '_Д1', sys.argv[2] if len(sys.argv) > 2 else '')
    io.open(out + '_Д1.pages', 'w', encoding='utf-8').write(sys.argv[2] if len(sys.argv) > 2 else '')   # для check_all.py
    print('ПЭ3 pages:', n)
