#include "ffglrenderwidget.h"
#include<QMouseEvent>
#include<QPainter>

void FFGLRenderWidget::ensureTextureSize(int width, int height)
{
    width = qMax(1, width);
    height = qMax(1, height);
    const int uvWidth = qMax(1, width / 2);
    const int uvHeight = qMax(1, height / 2);

    if(texYWidth != width || texYHeight != height){
        glBindTexture(GL_TEXTURE_2D, yTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        texYWidth = width;
        texYHeight = height;
    }
    if(texUVWidth != uvWidth || texUVHeight != uvHeight){
        glBindTexture(GL_TEXTURE_2D, uTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, uvWidth, uvHeight, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, vTexture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, uvWidth, uvHeight, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
        texUVWidth = uvWidth;
        texUVHeight = uvHeight;
    }
}

void FFGLRenderWidget::uploadPlane(GLuint texture, const uint8_t *data, int width, int height, int rowLength)
{
    glBindTexture(GL_TEXTURE_2D, texture);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, data);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

// 顶点数据（位置(x,y) + 纹理坐标(u,v)）
const QVector<float> FFGLRenderWidget::vertices = {
    -1.0f,  1.0f,  0.0f, 0.0f,  // 顶点0：左上
    -1.0f, -1.0f,  0.0f, 1.0f,  // 顶点1：左下
    1.0f, -1.0f,  1.0f, 1.0f,  // 顶点2：右下
    1.0f,  1.0f,  1.0f, 0.0f   // 顶点3：右上
};

const QVector<unsigned int> FFGLRenderWidget::indices = {0, 1, 2, 3};

FFGLRenderWidget::FFGLRenderWidget(QWidget *parent) : QOpenGLWidget(parent) {
    setMinimumSize(100,100);
    // 确保每个实例使用独立的着色器程序
    shaderProgram = new QOpenGLShaderProgram(this);
}

FFGLRenderWidget::~FFGLRenderWidget() {
    makeCurrent();
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vboVertice);
    glDeleteBuffers(1, &ebo);
    glDeleteTextures(1, &yTexture);
    glDeleteTextures(1, &uTexture);
    glDeleteTextures(1, &vTexture);

    // 清理着色器程序
    delete shaderProgram;

    doneCurrent();
}

void FFGLRenderWidget::setAspect(float aspect_)
{
    aspect = aspect_;
}

void FFGLRenderWidget::setBlackScreen()
{
    makeCurrent();
    hasFrame = false;

    // 配置纹理参数并初始化为黑色YUV数据
    uint8_t yData = 0;    // Y分量全0
    uint8_t uData = 128;  // U分量全128
    uint8_t vData = 128;  // V分量全128

    // 初始化Y纹理
    glBindTexture(GL_TEXTURE_2D, yTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &yData);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // 初始化U纹理
    glBindTexture(GL_TEXTURE_2D, uTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &uData);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // 初始化V纹理
    glBindTexture(GL_TEXTURE_2D, vTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &vData);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // 复位已分配纹理尺寸标记，下一次上传时重新分配
    texYWidth = texYHeight = 1;
    texUVWidth = texUVHeight = 1;

    update();
    doneCurrent();
}

void FFGLRenderWidget::setKeepRatio(bool flag)
{
    keepRatio = flag;
}

void FFGLRenderWidget::initializeGL() {
    initializeOpenGLFunctions();
    glClearColor(0.933f, 0.957f, 0.902f, 1.0f);

    // 初始化缓冲对象
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vboVertice);
    glGenBuffers(1, &ebo);

    // 配置顶点数据
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vboVertice);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(float), vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);

    // 设置顶点属性指针
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(1);

    // 解绑VAO
    glBindVertexArray(0);

    // 初始化纹理
    glGenTextures(1, &yTexture);
    glGenTextures(1, &uTexture);
    glGenTextures(1, &vTexture);

    //初始绑定为黑屏
    // 配置纹理参数并初始化为黑色YUV数据
    uint8_t yData = 0;    // Y分量全0
    uint8_t uData = 128;  // U分量全128
    uint8_t vData = 128;  // V分量全128

    // 初始化Y纹理
    glBindTexture(GL_TEXTURE_2D, yTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &yData);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // 初始化U纹理
    glBindTexture(GL_TEXTURE_2D, uTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &uData);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // 初始化V纹理
    glBindTexture(GL_TEXTURE_2D, vTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &vData);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // 加载着色器
    if (!shaderProgram->addShaderFromSourceFile(QOpenGLShader::Vertex, ":/shaderSource/source.vert") ||
            !shaderProgram->addShaderFromSourceFile(QOpenGLShader::Fragment, ":/shaderSource/source.frag") ||
            !shaderProgram->link()) {
        qCritical() << "Shader error:" << shaderProgram->log();
    }
}

void FFGLRenderWidget::paintGL() {
    // 画幅外留白颜色在每次绘制时显式设置，避免被 Qt 默认值覆盖
    glClearColor(0.933f, 0.957f, 0.902f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // 确保使用当前实例的着色器程序
    shaderProgram->bind();

    // 设置视口
    if(keepRatio){
        glViewport(viewportX, viewportY, viewportWidth, viewportHeight);
    }
    // 绑定纹理
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, yTexture);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, uTexture);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, vTexture);

    shaderProgram->setUniformValue("yTexture", 0);
    shaderProgram->setUniformValue("uTexture", 1);
    shaderProgram->setUniformValue("vTexture", 2);

    // 绘制四边形
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLE_FAN, 4, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    shaderProgram->release();
}

void FFGLRenderWidget::resizeGL(int w, int h) {
    if(keepRatio){
        const float targetAspect = aspect;
        const float currentAspect = static_cast<float>(w) / h;

        if (currentAspect > targetAspect) {
            // 窗口过宽，左右加黑边
            viewportWidth = static_cast<int>(h * targetAspect);
            viewportHeight = h;
            viewportX = (w - viewportWidth) / 2;
            viewportY = 0;
        } else {
            // 窗口过高，上下加黑边
            viewportWidth = w;
            viewportHeight = static_cast<int>(w / targetAspect);
            viewportX = 0;
            viewportY = (h - viewportHeight) / 2;
        }
    }
}

void FFGLRenderWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if(event->button() == Qt::LeftButton){
        emit mouseDoubleClick();
    }

    QOpenGLWidget::mouseDoubleClickEvent(event);
}

void FFGLRenderWidget::mousePressEvent(QMouseEvent *event)
{
    if(event->button() == Qt::LeftButton){
        emit mouseClick();
    }

    QOpenGLWidget::mousePressEvent(event);
}

void FFGLRenderWidget::setYUVData(uint8_t *yData, uint8_t *uData, uint8_t *vData, int width, int height) {
    makeCurrent();

    ensureTextureSize(width, height);
    uploadPlane(yTexture, yData, width, height, width);
    uploadPlane(uTexture, uData, width / 2, height / 2, width / 2);
    uploadPlane(vTexture, vData, width / 2, height / 2, width / 2);

    hasFrame = true;
    update();
    doneCurrent();

    delete[] yData;
    delete[] uData;
    delete[] vData;
}

void FFGLRenderWidget::setYUVData(AVFrame *frame)
{
    makeCurrent();

    int width = frame->width;
    int height = frame->height;

    // 尺寸不变时复用已分配纹理存储，只做 glTexSubImage2D 更新
    ensureTextureSize(width, height);
    uploadPlane(yTexture, frame->data[0], width, height, frame->linesize[0]);
    uploadPlane(uTexture, frame->data[1], width / 2, height / 2, frame->linesize[1]);
    uploadPlane(vTexture, frame->data[2], width / 2, height / 2, frame->linesize[2]);

    update();
    doneCurrent();

    hasFrame = true;

    av_frame_unref(frame);
    av_frame_free(&frame);
}
