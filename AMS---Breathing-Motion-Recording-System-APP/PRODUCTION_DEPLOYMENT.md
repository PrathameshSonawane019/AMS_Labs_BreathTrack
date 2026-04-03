# Production Deployment

This guide is only for production deployment using `docker-compose.prod.yml`.

For local development with Docker-managed PostgreSQL, use `DOCKER_SETUP.md`.

## Production Model

- Runs `frontend` and `backend` containers
- Uses external PostgreSQL defined in `.env.prod`
- Does not start any local database container

## Required `.env.prod`

```bash
ENV=prod
DB_USER=<user>
DB_PASSWORD=<password>
DB_HOST=<external-db-host>
DB_PORT=5432
DB_NAME=<database>
DB_SCHEMA=public
```

Keep `.env.prod` private and outside version control.

## Deploy

First deployment or after code changes:
```bash
docker compose -f docker-compose.prod.yml --env-file .env.prod up -d --build
```

Regular startup:
```bash
docker compose -f docker-compose.prod.yml --env-file .env.prod up -d
```

## Operate

Status:
```bash
docker compose -f docker-compose.prod.yml --env-file .env.prod ps
```

Logs:
```bash
docker compose -f docker-compose.prod.yml --env-file .env.prod logs -f
docker compose -f docker-compose.prod.yml --env-file .env.prod logs -f backend
docker compose -f docker-compose.prod.yml --env-file .env.prod logs -f frontend
```

Restart:
```bash
docker compose -f docker-compose.prod.yml --env-file .env.prod restart backend frontend
```

Stop:
```bash
docker compose -f docker-compose.prod.yml --env-file .env.prod down
```

## Health Checks

Backend docs endpoint:
```bash
curl http://localhost:8000/docs
```

TCP check for external DB from host:
```powershell
Test-NetConnection <DB_HOST> -Port 5432
```

If DB TCP is blocked, API routes that require DB will return 503.

## Access URLs

- Frontend: `http://<server-ip>:3000`
- Backend API: `http://<server-ip>:8000`
- API docs: `http://<server-ip>:8000/docs`
