import { Config } from './config';

interface ApiResponse {
    status: number;
    data: unknown;
}

type Handler = (req: Request) => ApiResponse;

enum LogLevel {
    DEBUG,
    INFO,
    WARN,
    ERROR,
}

class Logger {
    level: LogLevel;

    constructor(level: LogLevel) {
        this.level = level;
    }

    log(message: string): void {
        console.log(message);
    }
}

function createLogger(): Logger {
    return new Logger(LogLevel.INFO);
}

export { Logger, createLogger, LogLevel };
