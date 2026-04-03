#!/bin/bash

echo "========================================"
echo "  AMS Breathing Motion Recording System"
echo "  Starting All Services..."
echo "========================================"
echo ""

# Check if Docker is running
if ! docker info > /dev/null 2>&1; then
    echo "[ERROR] Docker is not running!"
    echo "Please start Docker and try again."
    exit 1
fi

echo "[1/3] Checking environment file..."
if [ ! -f .env ]; then
    echo "Creating .env file from template..."
    cp .env.example .env
    echo "[SUCCESS] .env file created"
else
    echo "[SUCCESS] .env file exists"
fi

echo ""
echo "[2/3] Building and starting containers..."
docker-compose up -d --build

if [ $? -ne 0 ]; then
    echo ""
    echo "[ERROR] Failed to start services!"
    exit 1
fi

echo ""
echo "[3/3] Waiting for services to be ready..."
sleep 5

echo ""
echo "========================================"
echo "  ✅ All Services Started Successfully!"
echo "========================================"
echo ""
echo "  Frontend:  http://localhost:3000"
echo "  Backend:   http://localhost:8000"
echo "  API Docs:  http://localhost:8000/docs"
echo ""
echo "To view logs: docker-compose logs -f"
echo "To stop:      docker-compose down"
echo ""
