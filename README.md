<div align="center">

<img src="docs/banner.svg" width="100%" alt="SCAS — Simple Codex Account Switcher" />

<br />
<br />

**Все аккаунты Codex. Лимиты перед глазами. Переключение в один клик.**

[![Release](https://img.shields.io/github/v/release/ewnry/scas?style=for-the-badge&color=95bc9e&label=SCAS)](https://github.com/ewnry/scas/releases/latest)
[![Windows](https://img.shields.io/badge/Windows-x64-586b60?style=for-the-badge)](https://github.com/ewnry/scas/releases/latest)
[![C++](https://img.shields.io/badge/C%2B%2B-20-718e79?style=for-the-badge&logo=cplusplus&logoColor=white)](source)
[![Downloads](https://img.shields.io/github/downloads/ewnry/scas/total?style=for-the-badge&color=586b60)](https://github.com/ewnry/scas/releases)

### [Скачать для Windows →](https://github.com/ewnry/scas/releases/latest)

[Возможности](#возможности) · [Быстрый старт](#быстрый-старт) · [Использование](#использование) · [Сборка](#сборка)

</div>

---

**SCAS** — Simple Codex Account Switcher. Небольшой переключатель аккаунтов для Windows: почта, тариф, остаток лимитов и banked-сбросы собраны в компактных строках.

<img src="docs/preview.png" width="100%" alt="Тёмная тема SCAS: аккаунты, планы, остатки лимитов и banked-сбросы" />

<sub>Демонстрационные аккаунты и значения. Реальные данные загружаются из установленного Codex.</sub>

## Возможности

| | Что умеет SCAS |
| :--- | :--- |
| **Аккаунты** | Добавление, переименование, поиск и удаление сохранённых входов |
| **Лимиты** | Остаток по периодам, тариф Free / Plus / Pro и дополнительные категории |
| **Banked** | Количество доступных сбросов без их расходования |
| **Переключение** | Перезапуск Codex с выбранным аккаунтом и общей локальной историей |
| **Автовход** | Почта и пароль, необязательный TOTP; дополнительные проверки вручную |
| **Интерфейс** | Светлая и тёмная темы, скрытие почты, автообновление |

## Быстрый старт

1. Скачайте **SCAS-portable.exe** из [последнего релиза](https://github.com/ewnry/scas/releases/latest).
2. Закройте старое окно переключателя, если оно открыто.
3. Запустите **SCAS-portable.exe**, добавьте аккаунт и нажмите **«Переключить»**.

> [!NOTE]
> Нужны установленный **Codex** и **Microsoft Edge WebView2 Runtime**. Автовход, Node.js, Playwright и Chromium встроены в EXE. При первом автовходе компоненты распаковываются автоматически. Компоненты автоматически распаковываются в `%LOCALAPPDATA%\SCAS\runtime`. Файлы рядом и установка Node.js/Edge не нужны.

Локальные чаты и проекты остаются общими. Облачные данные зависят от выбранного аккаунта. Существующие профили старого переключателя подхватываются автоматически.

## Использование

- **Переключить** — открыть Codex с выбранным аккаунтом.
- **Клик по имени** — подробные лимиты, переименование и папка.
- **Крестик** — удалить профиль и сохранённый вход. Основной и текущий профили защищены от удаления.
- **Настройки** — светлая/тёмная тема, скрытие почты, автообновление.
- **Сбросы** — доступное число banked-сбросов из ответа Codex. `—` означает, что сервер не предоставил число. Применение сбросов не выполняется.

При добавлении можно вставить `email | password`, `email----password----TOTP-secret` или строку с `:`, `;`, `,`, табуляцией, переносами строк и повторяющимися разделителями. Поля распознаются по содержимому. Для неоднозначных данных или пароля с разделителями используйте JSON: `{"email":"mail@example.com","password":"your password","secret":""}`. Имя необязательно. Пустое поле данных открывает обычный ручной вход. Номер, SMS, подтверждение почты и CAPTCHA проходятся вручную в окне браузера. Автовход рассчитан на аккаунты с почтой и паролем; формы провайдеров Google/Apple/Microsoft требуют ручного входа.

Пароли и TOTP-секреты не записываются в настройки: они передаются браузерному помощнику через локальный pipe. Сохранённые входы защищены Windows DPAPI. Данные совместимости хранятся в `%LOCALAPPDATA%\CodexAccountSwitch`; проекты и история не публикуются вместе с приложением.

## Сборка

Windows x64, Visual Studio C++ Build Tools и Windows SDK:

```powershell
npm install --prefix login-runtime --omit=dev
# Только для подготовки сборки:
$env:PLAYWRIGHT_BROWSERS_PATH = "$PWD\build\embedded-browser"
node login-runtime/node_modules/playwright/cli.js install chromium
powershell -NoProfile -ExecutionPolicy Bypass -File source\build.ps1
```

Результат — `SCAS.exe` в корне проекта. Сборка использует оптимизацию размера и удаление неиспользуемого кода. WebView2 SDK и nlohmann/json находятся в `source/vendor` вместе с уведомлениями поставщиков. Иконки интерфейса — SVG в `source/assets`.

## Проверено

Сборка MSVC с `/W4 /WX`; интерфейс, переключение сообщений, удаление и защиты профилей; Free/Plus/Pro, неизвестный тариф и banked-счётчик; TOTP по векторам RFC 6238; браузерный сценарий почта → пароль → TOTP на перехваченных тестовых страницах. Реальный автовход зависит от текущих форм сервиса и дополнительных проверок.

---

<div align="center">
<sub>SCAS · by <a href="https://github.com/ewnry">ewnry</a> · самостоятельный проект, не официальный продукт OpenAI</sub>
</div>
