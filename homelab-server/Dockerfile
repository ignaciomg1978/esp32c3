FROM python:3.12-alpine
WORKDIR /app
COPY server.py .
USER nobody
EXPOSE 8787
CMD ["python3", "server.py"]
