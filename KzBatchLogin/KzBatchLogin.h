#pragma once

#ifndef __AFXWIN_H__
    #error "在包含此文件之前包含 stdafx.h 以生成 PCH 文件"
#endif

#include "Resource.h"

class CKzBatchLoginApp : public CWinApp
{
public:
    CKzBatchLoginApp();

public:
    virtual BOOL InitInstance();

    DECLARE_MESSAGE_MAP()
};

extern CKzBatchLoginApp theApp;
