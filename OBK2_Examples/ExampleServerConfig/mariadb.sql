-- Run once as a migration user in an empty database. Use binary comparisons
-- for the client-supplied bytes and never grant ALTER to the service account.
CREATE TABLE login_realm (
    id INTEGER PRIMARY KEY CHECK(id=1),
    salt VARBINARY(43) NOT NULL
) ENGINE=InnoDB;
CREATE TABLE accounts (
    userID INTEGER PRIMARY KEY AUTO_INCREMENT,
    nick VARBINARY(64) NOT NULL UNIQUE,
    cdkey VARBINARY(96) NOT NULL UNIQUE,
    email VARBINARY(254) NOT NULL,
    verifier VARBINARY(255) NOT NULL,
    banned INTEGER NOT NULL DEFAULT 0
) ENGINE=InnoDB;
CREATE TABLE validcdkeys (cdkey VARBINARY(96) PRIMARY KEY) ENGINE=InnoDB;
CREATE TABLE friendlist (
    player INTEGER NOT NULL REFERENCES accounts(userID),
    notifier INTEGER NOT NULL REFERENCES accounts(userID),
    PRIMARY KEY (player, notifier)
) ENGINE=InnoDB;
CREATE TABLE ignorelist (
    recipient INTEGER NOT NULL REFERENCES accounts(userID),
    sender INTEGER NOT NULL REFERENCES accounts(userID),
    PRIMARY KEY (recipient, sender)
) ENGINE=InnoDB;
CREATE TABLE serverlog (
    logged TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
    metric VARBINARY(128) NOT NULL,
    sample REAL NOT NULL
) ENGINE=InnoDB;
