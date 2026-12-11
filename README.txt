SCAS portable

Запустите SCAS-portable.exe или SCAS.exe. Для автовхода достаточно одного EXE.
Node.js, Playwright, Chromium и помощник встроены; первый вход автоматически распакует их в %LOCALAPPDATA%\SCAS\runtime.
Данные: почта----пароль----2FA, почта|пароль, разделители : ; , пробелы, табуляция, переносы строк, повторяющиеся разделители.
Для неоднозначных полей используйте JSON с email, password, secret.
Номер, SMS и CAPTCHA проходятся вручную.
Codex и WebView2 Runtime требуются для приложения.

SCAS 2.2: выбор Codex / Freehand в верхней части окна. Поддерживается Freehand (Unofficial Windows), порт saharben/freehand-windows. Аккаунты Freehand требуют отдельного входа; лимиты и banked пока не загружаются.

SCAS 2.3: режим Codex CLI с общим входом Codex; Freehand завершает вход по подтверждению сохранения. Общие лимиты Freehand загружаются через совпадающий аккаунт Codex.
