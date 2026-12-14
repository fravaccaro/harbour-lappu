#include "secretsstore.h"

// A desktop build has no Sailfish Secrets. The credentials the tests set
// through Config are the ones the APIs use, and no password is read back
// from a store, so nothing here has to keep one.
SecretsStore::SecretsStore(QObject *parent)
    : QObject(parent)
    , m_collectionExists(false)
{
}

void SecretsStore::load()
{
    emit loaded(QString());
}

void SecretsStore::save(const QString &)
{
}

void SecretsStore::remove()
{
}
