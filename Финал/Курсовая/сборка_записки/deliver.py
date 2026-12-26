"""Раскладка собранного по папкам сдачи и пересборка zip КП3.
Usage: py -3 deliver.py <папка_сборки>   (в ней full.docx/pdf и kp3.docx/pdf)"""
import os, shutil, sys, zipfile
sys.stdout.reconfigure(encoding='utf-8')
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
G = os.path.join(ROOT, 'ГОТОВО_курсовая_H2')
K3 = '434701_Мурачев_ВК_КП3'
DES = 'ГУИР.6-05-0611-05.114'
B = sys.argv[1]
SH = os.path.join(HERE, '_sheets')
for f in ('full.pdf', 'full.docx', 'kp3.pdf', 'kp3.docx'):
    if not os.path.getsize(os.path.join(B, f)): raise SystemExit('пустой ' + f)
CP = [(os.path.join(B, 'full.docx'), [os.path.join(ROOT, 'Пояснительная записка H2 (СТП).docx'), os.path.join(G, '1_Пояснительная записка (полная).docx')]),
      (os.path.join(B, 'full.pdf'), [os.path.join(ROOT, 'Пояснительная записка H2 (СТП).pdf'), os.path.join(G, '1_Пояснительная записка (полная).pdf')])]
K3DIRS = [os.path.join(G, '3_КП3_сдача', K3), os.path.join(ROOT, K3)]
CP.append((os.path.join(B, 'kp3.pdf'), [os.path.join(d, 'Пояснительная записка.pdf') for d in K3DIRS]))
SHEETS = {'E1n.pdf': f'{DES} Э1 Схема электрическая структурная (А3).pdf', 'E2n.pdf': f'{DES} Э2 Схема электрическая функциональная (А3).pdf',
          'E2.drawio': f'{DES} Э2 Схема электрическая функциональная (А3).drawio',
          'E3.pdf': f'{DES} Э3 Схема электрическая принципиальная (А3, 2 листа).pdf', 'doc_ПЭ3.pdf': f'{DES} ПЭ3 Перечень элементов.pdf'}
CHERT = [os.path.join(G, '2_Чертежи'), os.path.join(ROOT, 'чертежи')]
# КП3 — как у сдающих: только PDF, схемы под именами приложений
APPX = {'E1n.pdf': 'Приложение А (Структурная схема).pdf', 'E2n.pdf': 'Приложение Б (Функциональная схема).pdf',
        'E3.pdf': 'Приложение В (Принципиальная схема).pdf', 'doc_ПЭ3.pdf': 'Приложение Г (Перечень элементов).pdf'}
for s, d in SHEETS.items():
    CP.append((os.path.join(SH, s), [os.path.join(x, d) for x in CHERT]))
for s, d in APPX.items():
    CP.append((os.path.join(SH, s), [os.path.join(x, d) for x in K3DIRS]))
for s, d in {'pd1.pdf': 'Приложение Д (Схема программы).pdf', 'doc_Д1.pdf': 'Приложение Ж (Ведомость документов).pdf'}.items():
    CP.append((os.path.join(SH, s), [os.path.join(x, d) for x in K3DIRS]))
# Приложение Е (листинг) — страницы приложения Е из полной записки отдельным PDF
from pypdf import PdfReader, PdfWriter
rd_ = PdfReader(os.path.join(B, 'full.pdf'))
txt = [(pg.extract_text() or '') for pg in rd_.pages]
e0 = next((i for i, t in enumerate(txt) if 'ПРИЛОЖЕНИЕ Е' in t), None)
e1 = next((i for i, t in enumerate(txt) if 'ПРИЛОЖЕНИЕ Ж' in t), len(txt))
if e0 is not None:
    w = PdfWriter()
    for i in range(e0, e1): w.add_page(rd_.pages[i])
    lst = os.path.join(B, 'appE.pdf')
    with open(lst, 'wb') as fh: w.write(fh)
    CP.append((lst, [os.path.join(x, 'Приложение Е (Исходный текст программы).pdf') for x in K3DIRS]))
else: print('не найдено ПРИЛОЖЕНИЕ Е в full.pdf')
# старые имена (ГУИР…, drawio, docx записки) из папок КП3 убрать
for x in K3DIRS:
    for f in os.listdir(x):
        if f.startswith(DES) or f.endswith('.drawio') or f == 'Пояснительная записка.docx': os.remove(os.path.join(x, f))
for s, d in {'doc_Д1.pdf': f'{DES} Д1 Ведомость документов.pdf', 'pd1.pdf': f'{DES} ПД1 Схема программы (А3).pdf'}.items():
    CP.append((os.path.join(SH, s), [os.path.join(x, d) for x in CHERT]))
PNG = {'E1n.png': f'{DES} Э1 Схема электрическая структурная (А3).png', 'E2n.png': f'{DES} Э2 Схема электрическая функциональная (А3).png',
       'E3_1.png': f'{DES} Э3 лист 1.png', 'E3_2.png': f'{DES} Э3 лист 2.png', 'pd1.png': f'{DES} ПД1 Схема программы (А3).png'}
for s, d in PNG.items(): CP.append((os.path.join(SH, s), [os.path.join(ROOT, 'чертежи', d)]))
CP.append((os.path.join(SH, 'stickers.pdf'), [os.path.join(G, '6_Наклейки в корпус (печать А4).pdf'), os.path.join(ROOT, 'чертежи', 'Наклейки в корпус.pdf')]))
# КП5 — полная записка (разделы 1–6, заключение) и все приложения, только PDF (КП4 уже сдан и не меняется)
K4 = '434701_Мурачев_ВК_КП5'
K4DIRS = [os.path.join(G, '3_КП5_сдача', K4), os.path.join(ROOT, K4)]
for x in K4DIRS: os.makedirs(x, exist_ok=True)
for src, name in [(os.path.join(B, 'full.pdf'), 'Пояснительная записка.pdf'), (os.path.join(G, '4_Лист задания.pdf'), 'Лист задания.pdf'),
                  (os.path.join(G, '4_Титульный лист.pdf'), 'Титульный лист.pdf')] + \
                 [(os.path.join(SH, s), d) for s, d in APPX.items()] + \
                 [(os.path.join(SH, 'pd1.pdf'), 'Приложение Д (Схема программы).pdf'), (os.path.join(SH, 'doc_Д1.pdf'), 'Приложение Ж (Ведомость документов).pdf')]:
    CP.append((src, [os.path.join(x, name) for x in K4DIRS]))
if e0 is not None: CP.append((lst, [os.path.join(x, 'Приложение Е (Исходный текст программы).pdf') for x in K4DIRS]))
n = 0
for src, dsts in CP:
    if not os.path.exists(src): print('нет источника', src); continue
    for d in dsts:
        shutil.copyfile(src, d); n += 1
# zip КП3 из папки сдачи
d = K3DIRS[0]; z = d + '.zip'
with zipfile.ZipFile(z + '.tmp', 'w', zipfile.ZIP_DEFLATED) as Z:
    for f in sorted(os.listdir(d)):
        if f.endswith('.pdf'): Z.write(os.path.join(d, f), K3 + '/' + f)   # в архив — только PDF
os.replace(z + '.tmp', z)
d4 = K4DIRS[0]; z4 = d4 + '.zip'
with zipfile.ZipFile(z4 + '.tmp', 'w', zipfile.ZIP_DEFLATED) as Z:
    for f in sorted(os.listdir(d4)):
        if f.endswith('.pdf'): Z.write(os.path.join(d4, f), K4 + '/' + f)
os.replace(z4 + '.tmp', z4)
print('КП5 zip:', len(zipfile.ZipFile(z4).namelist()), 'файлов')
print(f'скопировано файлов: {n}; zip: {len(zipfile.ZipFile(z).namelist())} файлов')
