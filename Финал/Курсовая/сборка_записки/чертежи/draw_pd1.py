"""ПД1 — схема программы устройства контроля (ГОСТ 19.701–90, СТП 01–2024 табл. 3.22), А3.
Символы: терминатор, подготовка, процесс, предопределенный процесс, данные, решение, соединитель.
Цикл программы замкнут решением «Работа продолжается?» (символ «граница цикла» не используется).
Колонки обходят основную надпись; переходы между колонками — через соединители А, Б, В, Г.
Usage: py -3 draw_pd1.py <out>"""
import sys
sys.path.insert(0, __file__.rsplit('\\', 1)[0] if '\\' in __file__ else '.')
from eskd import Sheet, LW_LINE, K, save_lossless_pdf

STAMP = dict(designation='ГУИР.6-05-0611-05.114 ПД1', developer='Мурачев', checker='Селезнев', liter='У',
             name='Микропроцессорное устройство\nдистанционного управления\nобъектом\nСхема программы',
             org='БГУИР, гр. 434701', sheet='1', sheets='1')
W, H = 56.0, 14.0          # процесс, данные, подготовка
DW, DH = 56.0, 18.0        # решение
R = 4.0                    # соединитель
TH = 3.0                   # высота шрифта в символах
G = 7.0                    # зазор между символами по вертикали


class Flow:
    def __init__(self, s):
        self.s = s

    def num(self, x, y, n):
        """номер блока — в верхней части символа в разрыве контура (СТП, табл. 3.23); (x, y) — центр разрыва"""
        s = self.s
        w = 1.6 + 1.5 * len(f'{n:02d}')
        s.d.rectangle([s.P(x - w / 2, y - 1.0), s.P(x + w / 2, y + 1.0)], fill='white')
        s.text(x, y, f'{n:02d}', 2.5)

    def proc(self, x, y, n, t, pre=False):
        s = self.s
        s.rect(x - W / 2, y - H / 2, W, H)
        if pre:
            for dx in (-W / 2 + 3, W / 2 - 3):
                s.line([(x + dx, y - H / 2), (x + dx, y + H / 2)])
        s.text_fit(x, y, W - (9 if pre else 4), t, TH)
        self.num(x - W / 2 + 8, y - H / 2, n)

    def data(self, x, y, n, t):
        """данные (ввод-вывод) — параллелограмм"""
        s, k = self.s, 4.0
        s.line([(x - W / 2 + k, y - H / 2), (x + W / 2, y - H / 2), (x + W / 2 - k, y + H / 2),
                (x - W / 2, y + H / 2), (x - W / 2 + k, y - H / 2)])
        s.text_fit(x, y, W - 2 * k - 3, t, TH)
        self.num(x - W / 2 + 11, y - H / 2, n)

    def prep(self, x, y, n, t):
        """подготовка — шестиугольник"""
        s, k = self.s, 5.0
        s.line([(x - W / 2 + k, y - H / 2), (x + W / 2 - k, y - H / 2), (x + W / 2, y), (x + W / 2 - k, y + H / 2),
                (x - W / 2 + k, y + H / 2), (x - W / 2, y), (x - W / 2 + k, y - H / 2)])
        s.text_fit(x, y, W - 2 * k - 2, t, TH)
        self.num(x - W / 2 + 12, y - H / 2, n)

    def term(self, x, y, n, t):
        s, w, h = self.s, 40.0, 12.0
        s.d.rounded_rectangle([s.P(x - w / 2, y - h / 2), s.P(x + w / 2, y + h / 2)],
                              radius=h / 2 * K, outline='black', width=max(1, int(LW_LINE * K)))
        s.text(x, y, t, TH)
        self.num(x - w / 2 + 9, y - h / 2, n)

    def dec(self, x, y, n, t):
        s = self.s
        s.line([(x, y - DH / 2), (x + DW / 2, y), (x, y + DH / 2), (x - DW / 2, y), (x, y - DH / 2)])
        s.text_fit(x, y, DW * 0.62, t, 2.8)
        self.num(x - 3 * DW / 8, y - DH / 8, n)

    def conn(self, x, y, letter):
        s = self.s
        s.d.ellipse([s.P(x - R, y - R), s.P(x + R, y + R)], outline='black', width=max(1, int(LW_LINE * K)))
        s.text(x, y, letter, 3.5)

    def v(self, x, y1, y2):
        self.s.line([(x, y1), (x, y2)])

    def label(self, x, y, t, a='lm'):
        self.s.text(x, y, t, 2.5, a)


def draw(out):
    s = Sheet(420, 297)
    s.frame(STAMP['designation'])
    s.stamp_form1(STAMP, full=True)
    f = Flow(s)

    def chain(x, y0, items):
        """символы друг под другом от точки y0; возвращает (нижняя точка, центр последнего)"""
        y, last = y0, y0
        for kind, n, t in items:
            h = DH if kind == 'dec' else (12.0 if kind == 'term' else H)
            yc = y + G + h / 2
            f.v(x, y, yc - h / 2)
            if kind == 'proc': f.proc(x, yc, n, t)
            elif kind == 'pre': f.proc(x, yc, n, t, True)
            elif kind == 'data': f.data(x, yc, n, t)
            elif kind == 'prep': f.prep(x, yc, n, t)
            elif kind == 'dec': f.dec(x, yc, n, t)
            elif kind == 'term': f.term(x, yc, n, t)
            y, last = yc + h / 2, yc
        return y, last

    def opt(x, bx, ytop, n, cond, items):
        """решение: «Да» — вниз через items, «Нет» — обход справа до точки слияния"""
        yd = ytop + G + DH / 2
        f.v(x, ytop, yd - DH / 2)
        f.dec(x, yd, n, cond)
        f.label(x + 1.5, yd + DH / 2 + 2.5, 'Да')
        f.label(x + DW / 2 + 1, yd - 2.5, 'Нет')
        yb, _ = chain(x, yd + DH / 2, items)
        merge = yb + G
        f.v(x, yb, merge)
        s.line([(x + DW / 2, yd), (bx, yd), (bx, merge), (x, merge)])
        s.arrow(bx, merge, x, merge, 2.5)
        return merge

    def conn_in(x, y, letter):
        f.conn(x, y, letter)
        return y + R

    def conn_out(x, y0, letter):
        yc = y0 + G + R - 2
        f.v(x, y0, yc - R)
        f.conn(x, yc, letter)
        return yc + R

    # ── колонка 1: начальная настройка ─────────────────────────────────────
    x = 55
    f.term(x, 32, 1, 'Начало')
    y, _ = chain(x, 38, [('prep', 2, 'Начальные значения\nпеременных'),
                         ('proc', 3, 'Настройка выводов\nмикроконтроллера'),
                         ('data', 4, 'Чтение настроек\nиз памяти NVS')])
    y = opt(x, x + 34, y, 5, 'Ошибка\nCRC-16?', [('proc', 6, 'Запись значений\nпо умолчанию')])
    y, _ = chain(x, y, [('proc', 7, 'Инициализация АЦП и\nдатчика температуры'),
                        ('proc', 8, 'Инициализация I2C,\nвыбор индикатора'),
                        ('pre', 9, 'Калибровка\nдатчика наклона'),
                        ('proc', 10, 'Инициализация\nрадиомодуля'),
                        ('proc', 11, 'Запуск журнала и\nсторожевого таймера')])
    print('низ колонки 1:', conn_out(x, y, 'А'))

    # ── колонка 2: измерения и кнопки ──────────────────────────────────────
    x = 128
    y = conn_in(x, 24, 'А')
    y, _ = chain(x, y, [('pre', 12, 'Звуковые сигналы\nсобытий')])
    y = opt(x, x + 34, y, 13, 'Прошло\n100 мс?', [('data', 14, 'Ввод давления\nс датчика'),
                                                  ('pre', 15, 'Проверка защит\nпо давлению'),
                                                  ('data', 16, 'Ввод угла\nнаклона'),
                                                  ('pre', 17, 'Проверка защиты\nпо наклону')])
    y = opt(x, x + 34, y, 18, 'Прошла\n1 с?', [('data', 19, 'Ввод\nтемпературы')])
    y, _ = chain(x, y, [('pre', 20, 'Управление\nвентиляторами'),
                        ('data', 21, 'Опрос кнопок\nSB1–SB3')])
    print('низ колонки 2:', conn_out(x, y, 'Б'))

    # ── колонка 3: радиоканал; конец цикла ─────────────────────────────────
    global G
    G = 5.5
    x = 200
    y = conn_in(x, 24, 'Б')
    y, _ = chain(x, y, [('data', 22, 'Прием пакета\nпо радиоканалу')])
    y = opt(x, x + 34, y, 23, 'Принята\nкоманда?', [('pre', 24, 'Исполнение\nкоманды')])
    y, _ = chain(x, y, [('pre', 25, 'Контроль связи,\nсмена канала')])
    y = opt(x, x + 34, y, 26, 'Прошло\n100 мс?', [('data', 27, 'Передача пакета\nсостояния')])
    y = conn_out(x, y, 'В')
    y = conn_in(x, y + 3 + R, 'Г')
    y, yd = chain(x, y, [('data', 38, 'Вывод на индикатор\nи светодиоды'),
                         ('dec', 39, 'Работа\nпродолжается?')])
    f.label(x + DW / 2 + 1, yd - 2.5, 'Да')
    f.label(x + 1.5, yd + DH / 2 + 2.5, 'Нет')
    s.line([(x + DW / 2, yd), (x + DW / 2 + 8, yd)])
    s.arrow(x + DW / 2, yd, x + DW / 2 + 8, yd, 2.5)
    f.conn(x + DW / 2 + 8 + R, yd, 'А')
    print('решение 39 (должно быть выше 233):', yd + R)
    y, _ = chain(x, y, [('term', 40, 'Конец')])
    print('низ колонки 3:', y)
    G = 7.0

    # ── колонка 4 и боковая: продувка, отключение, регулирование ───────────
    x, xs, bx = 280, 352, 395
    y = conn_in(x, 24, 'В')
    yd = y + G + DH / 2
    f.v(x, y, yd - DH / 2)
    f.dec(x, yd, 28, 'Идет\nпродувка?')
    f.label(x + DW / 2 + 1, yd - 2.5, 'Да')
    f.label(x + 1.5, yd + DH / 2 + 2.5, 'Нет')
    s.line([(x + DW / 2, yd), (xs - DW / 2, yd)])
    s.arrow(x + DW / 2, yd, xs - DW / 2, yd, 2.5)
    f.dec(xs, yd, 29, 'P ≤ 0,05 бар или\nистекло 90 с?')
    f.label(xs + 1.5, yd + DH / 2 + 2.5, 'Да')
    f.label(xs + DW / 2 + 1, yd - 2.5, 'Нет')
    yb, _ = chain(xs, yd + DH / 2, [('proc', 30, 'Закрыть клапан,\nзавершить продувку')])
    m = yb + G
    f.v(xs, yb, m)
    s.line([(xs + DW / 2, yd), (bx, yd), (bx, m), (xs, m)])
    s.arrow(bx, m, xs, m, 2.5)
    yc = conn_out(xs, m, 'Г')
    # отключение
    y0 = yd + DH / 2
    yd = yc + G + DH / 2 - 2
    f.v(x, y0, yd - DH / 2)
    f.dec(x, yd, 31, 'Выключено или\nблокировка?')
    f.label(x + DW / 2 + 1, yd - 2.5, 'Да')
    f.label(x + 1.5, yd + DH / 2 + 2.5, 'Нет')
    s.line([(x + DW / 2, yd), (xs - W / 2, yd)])
    s.arrow(x + DW / 2, yd, xs - W / 2, yd, 2.5)
    f.proc(xs, yd, 32, 'Отключить ключ,\nклапан и поджиг')
    conn_out(xs, yd + H / 2, 'Г')
    # регулирование
    y, _ = chain(x, yd + DH / 2, [('proc', 33, 'Импульс газа\nс поджигом')])
    yd = y + G + DH / 2
    f.v(x, y, yd - DH / 2)
    f.dec(x, yd, 34, 'P < Pц?')
    f.label(x + 1.5, yd + DH / 2 + 2.5, 'Да')
    f.label(x + DW / 2 + 1, yd - 2.5, 'Нет')
    yb, _ = chain(x, yd + DH / 2, [('proc', 35, 'Открыть ключ\nэлектролизера')])
    s.line([(x + DW / 2, yd), (xs - W / 2, yd)])
    s.arrow(x + DW / 2, yd, xs - W / 2, yd, 2.5)
    f.proc(xs, yd, 36, 'Закрыть ключ\nэлектролизера')
    m = yb + G
    f.v(x, yb, m)
    s.line([(xs, yd + H / 2), (xs, m), (x, m)])
    s.arrow(xs, m, x, m, 2.5)
    y, _ = chain(x, m, [('pre', 37, 'Контроль роста\nдавления')])
    print('низ колонки 4 (должно быть меньше 237):', conn_out(x, y, 'Г'))

    s.save(out + '.png')
    save_lossless_pdf(out + '.pdf', [s])


if __name__ == '__main__':
    draw(sys.argv[1])
    print('ok')
