# License terms: see repository root LICENSE.
FROM python:3.12-slim
WORKDIR /srv
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt \
    && useradd --system online \
    && mkdir /data \
    && chown online /data
COPY online_server online_server
USER online
VOLUME /data
EXPOSE 7788
HEALTHCHECK --interval=10s --timeout=3s CMD ["python", "-c", "import urllib.request; urllib.request.urlopen('http://127.0.0.1:7788/health', timeout=2)"]
CMD ["python", "-m", "online_server", "--host", "0.0.0.0", "--database", "/data/online.sqlite3"]
