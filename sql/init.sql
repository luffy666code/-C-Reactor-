CREATE DATABASE IF NOT EXISTS live_room DEFAULT CHARACTER SET utf8mb4 COLLATE utf8mb4_unicode_ci;

USE live_room;

CREATE TABLE IF NOT EXISTS `user` (
    id BIGINT PRIMARY KEY,
    nickname VARCHAR(64),
    create_time DATETIME
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `room` (
    id BIGINT PRIMARY KEY,
    anchor_id BIGINT,
    title VARCHAR(128),
    create_time DATETIME,
    INDEX idx_anchor_id(anchor_id)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `danmu_message` (
    id BIGINT AUTO_INCREMENT PRIMARY KEY,
    room_id BIGINT NOT NULL,
    uid BIGINT NOT NULL,
    content VARCHAR(512) NOT NULL,
    create_time DATETIME NOT NULL,
    INDEX idx_room_time(room_id, create_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;

CREATE TABLE IF NOT EXISTS `gift_record` (
    id BIGINT AUTO_INCREMENT PRIMARY KEY,
    room_id BIGINT NOT NULL,
    uid BIGINT NOT NULL,
    gift_id BIGINT NOT NULL,
    gift_count INT NOT NULL,
    create_time DATETIME NOT NULL,
    INDEX idx_room_time(room_id, create_time)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
