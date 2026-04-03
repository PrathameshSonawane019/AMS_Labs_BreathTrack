@echo off
echo ========================================
echo   AMS Breathing Motion Recording System
echo   Starting All Services...
echo ========================================
echo.

REM Check if Docker is running
docker info >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Docker is not running!
    echo Please start Docker Desktop and try again.
    pause
    exit /b 1
)

echo [1/3] Checking environment file...
if not exist .env (
    echo Creating .env file from template...
    copy .env.example .env
    echo [SUCCESS] .env file created
) else (
    echo [SUCCESS] .env file exists
)

echo.
echo [2/3] Building and starting containers...
docker-compose up -d --build

if %errorlevel% neq 0 (
    echo.
    echo [ERROR] Failed to start services!
    pause
    exit /b 1
)

echo.
echo [3/3] Waiting for services to be ready...
timeout /t 5 /nobreak >nul

echo.
echo ========================================
echo   ✅ All Services Started Successfully!
echo ========================================
echo.
echo   Frontend:  http://localhost:3000
echo   Backend:   http://localhost:8000
echo   API Docs:  http://localhost:8000/docs
echo.
echo To view logs: docker-compose logs -f
echo To stop:      docker-compose down
echo.
pause
